#include "BusSession.h"

#include <QDateTime>
#include <QMetaObject>
#include <QThread>

#include <cstring>

namespace {
constexpr int  kBatchMaxFrames = 256;   ///< 单批最多帧数
constexpr qint64 kBatchMaxDelayMs = 20; ///< 单批最长攒批时间

qint64 nowUs()
{
    return QDateTime::currentMSecsSinceEpoch() * 1000;
}

QString errorText()
{
    return QString::fromLocal8Bit(VC_GetLastError());
}
} // namespace

BusSession &BusSession::instance()
{
    static BusSession session;
    return session;
}

BusSession::BusSession(QObject *parent) : QObject(parent)
{
    qRegisterMetaType<TraceFrame>("TraceFrame");
}

BusSession::~BusSession()
{
    close();
}

UdsConfig BusSession::udsConfig() const
{
    return m_uds.config();
}

void BusSession::setUdsConfig(const UdsConfig &config)
{
    m_uds.setConfig(config);
}

void BusSession::log(const QString &text)
{
    QMetaObject::invokeMethod(
        this, [this, text]() { emit framesLogged(QVector<TraceFrame>(), QStringList{text}); },
        Qt::QueuedConnection);
}

bool BusSession::open(const QString &busName, QString *error)
{
    if (m_handle) {
        if (error)
            error->clear();
        return true;
    }

    const QByteArray name = busName.toLocal8Bit();
    VC_Handle *handle = nullptr;
    const VC_Status st = VC_Open(name.isEmpty() ? "Default" : name.constData(), &handle);
    if (st != VC_OK || !handle) {
        if (error)
            *error = errorText();
        return false;
    }

    m_handle = handle;
    m_busName = busName.isEmpty() ? QStringLiteral("Default") : busName;
    m_uds.reset();
    m_running.store(true);
    m_rxThread = std::thread([this]() { receiveLoop(); });

    emit connectionChanged(true, m_busName);
    return true;
}

void BusSession::close()
{
    if (!m_handle)
        return;

    m_running.store(false);
    if (m_rxThread.joinable())
        m_rxThread.join();

    VC_Close(m_handle);
    m_handle = nullptr;
    emit connectionChanged(false, m_busName);
}

bool BusSession::sendFrame(const CanSendRequest &request, QString *error)
{
    if (error)
        error->clear();
    if (!m_handle) {
        if (error)
            *error = QStringLiteral("总线未连接");
        return false;
    }
    if (request.data.size() > VC_MAX_DATA) {
        if (error)
            *error = QStringLiteral("数据长度超过 %1 字节").arg(VC_MAX_DATA);
        return false;
    }

    VC_Frame frame{};
    frame.id = request.id;
    frame.flags = static_cast<uint8_t>((request.extended ? VC_FLAG_EXT : 0)
                                       | (request.fd ? VC_FLAG_FD : 0)
                                       | (request.remote ? VC_FLAG_RTR : 0));
    frame.length = static_cast<uint8_t>(request.data.size());
    frame.dlc = static_cast<uint8_t>(request.dlc > 0 ? request.dlc : request.data.size());
    frame.timestamp_us = static_cast<uint64_t>(nowUs());
    std::memcpy(frame.data, request.data.constData(), static_cast<size_t>(request.data.size()));

    if (VC_Send(m_handle, &frame) != VC_OK) {
        if (error)
            *error = errorText();
        return false;
    }

    TraceFrame record;
    record.seq = ++m_seq;
    record.timestampUs = static_cast<qint64>(frame.timestamp_us);
    record.id = request.id;
    record.extended = request.extended;
    record.fd = request.fd;
    record.remote = request.remote;
    record.dir = FrameDirection::Tx;
    record.length = request.data.size();
    record.data = request.data;
    record.channel = m_busName;

    // GUI 线程调用发送，这里直接广播（接收线程的批次走队列，序号仍单调）
    emit framesLogged(QVector<TraceFrame>{record}, QStringList());
    return true;
}

void BusSession::deliverBatch(const QVector<TraceFrame> &frames, const QStringList &messages)
{
    emit framesLogged(frames, messages);
}

void BusSession::receiveLoop()
{
    QVector<TraceFrame> batch;
    QStringList messages;
    batch.reserve(kBatchMaxFrames);

    qint64 lastFlush = QDateTime::currentMSecsSinceEpoch();

    const auto flush = [&]() {
        if (batch.isEmpty() && messages.isEmpty())
            return;
        const QVector<TraceFrame> framesOut = batch;
        const QStringList logsOut = messages;
        batch.clear();
        messages.clear();
        QMetaObject::invokeMethod(
            this, [this, framesOut, logsOut]() { deliverBatch(framesOut, logsOut); },
            Qt::QueuedConnection);
        lastFlush = QDateTime::currentMSecsSinceEpoch();
    };

    while (m_running.load()) {
        VC_Frame frame{};
        if (VC_Receive(m_handle, &frame, 10) == VC_OK) {
            const UdsReplyInfo reply = m_uds.handleFrame(frame, [this](const VC_Frame &out) {
                if (m_handle)
                    VC_Send(m_handle, &out);
            });

            TraceFrame record;
            record.seq = ++m_seq;
            record.timestampUs = nowUs();
            record.id = frame.id;
            record.extended = (frame.flags & VC_FLAG_EXT) != 0;
            record.fd = (frame.flags & VC_FLAG_FD) != 0;
            record.remote = (frame.flags & VC_FLAG_RTR) != 0;
            record.dir = FrameDirection::Rx;
            record.length = frame.length;
            record.data = QByteArray(reinterpret_cast<const char *>(frame.data), frame.length);
            record.channel = m_busName;
            batch.append(record);

            if (!reply.request.isEmpty()) {
                const QString reqHex = QString::fromLatin1(reply.request.toHex(' ')).toUpper();
                if (reply.matched) {
                    messages << QStringLiteral("UDS 请求 [%1] → 回放响应 [%2]（%3 帧）")
                                    .arg(reqHex,
                                         QString::fromLatin1(reply.response.toHex(' ')).toUpper())
                                    .arg(reply.framesSent);
                } else {
                    messages << QStringLiteral("UDS 请求 [%1] 未配置响应，已忽略").arg(reqHex);
                }
            }
        }

        const qint64 elapsed = QDateTime::currentMSecsSinceEpoch() - lastFlush;
        if (batch.size() >= kBatchMaxFrames || (!batch.isEmpty() && elapsed >= kBatchMaxDelayMs))
            flush();
    }

    flush();
}
