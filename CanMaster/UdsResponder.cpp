#include "UdsResponder.h"

#include <QMutexLocker>
#include <QtGlobal>
#include <cstring>

void UdsResponder::setConfig(const UdsConfig &config)
{
    QMutexLocker lock(&m_mutex);
    m_cfg = config;
    m_map.clear();
    for (const UdsEntry &entry : config.entries) {
        if (entry.request.isEmpty() || entry.response.isEmpty())
            continue;
        m_map.insert(normalizedHex(entry.request), entry.response);
    }
    m_rxActive = false;
    m_rxTotal  = 0;
    m_rxSn     = 1;
    m_rxBuf.clear();
}

UdsConfig UdsResponder::config() const
{
    QMutexLocker lock(&m_mutex);
    return m_cfg;
}

void UdsResponder::reset()
{
    QMutexLocker lock(&m_mutex);
    m_rxActive = false;
    m_rxTotal  = 0;
    m_rxSn     = 1;
    m_rxBuf.clear();
}

QString UdsResponder::normalizedHex(const QByteArray &bytes)
{
    return QString::fromLatin1(bytes.toHex()).toUpper();
}

bool UdsResponder::findResponse(const QByteArray &request, QByteArray &response) const
{
    const auto it = m_map.constFind(normalizedHex(request));
    if (it == m_map.constEnd())
        return false;
    response = it.value();
    return true;
}

VC_Frame UdsResponder::buildFrame(uint32_t canId, const uint8_t *data, int len, bool fd) const
{
    VC_Frame f{};
    const bool ext = (canId & 0x80000000u) != 0;
    f.id = canId & 0x1FFFFFFFu;
    if (ext)
        f.flags |= VC_FLAG_EXT;
    if (fd || len > 8)
        f.flags |= VC_FLAG_FD;
    const int n = qBound(0, len, 64);
    f.dlc = f.length = static_cast<uint8_t>(n);
    if (n > 0)
        std::memcpy(f.data, data, static_cast<size_t>(n));
    return f;
}

void UdsResponder::sendFlowControl(const std::function<void(const VC_Frame &)> &send)
{
    if (!send)
        return;
    // FC.Continue：FS=0, BS=0, STmin=0；与 VectorIsoTp 一致填充到 8 字节
    uint8_t buf[8];
    std::memset(buf, 0xAA, sizeof(buf));
    buf[0] = 0x30;
    buf[1] = 0x00;
    buf[2] = 0x00;
    send(buildFrame(m_cfg.resCanId, buf, 8, m_cfg.isFdMode));
}

int UdsResponder::sendResponse(const QByteArray &response,
                               const std::function<void(const VC_Frame &)> &send)
{
    if (response.isEmpty() || !send)
        return 0;

    const QByteArray data = response.left(4095);   // ISO-TP FF 长度字段 12 位上限
    const bool fd = m_cfg.isFdMode;
    int sentFrames = 0;

    // ── 单帧 ──
    if (data.size() <= maxSingleData(fd)) {
        uint8_t buf[64];
        std::memset(buf, 0, sizeof(buf));
        int idx = 0;
        if (!fd || data.size() <= 7) {
            // 1 字节 PCI（低 4 位为长度），经典 CAN / CAN-FD 小帧均按此格式
            buf[idx++] = static_cast<uint8_t>(0x00 | data.size());
        } else {
            // CAN-FD 扩展 SF：0x00 + 长度字节
            buf[idx++] = 0x00;
            buf[idx++] = static_cast<uint8_t>(data.size());
        }
        std::memcpy(buf + idx, data.constData(), static_cast<size_t>(data.size()));
        idx += data.size();
        int frameLen = idx;
        if (!fd || idx < 8) {
            while (idx < 8)
                buf[idx++] = 0xAA;
            frameLen = 8;
        }
        send(buildFrame(m_cfg.resCanId, buf, frameLen, fd));
        ++sentFrames;
        return sentFrames;
    }

    // ── 首帧 FF ──
    uint8_t buf[64];
    std::memset(buf, 0, sizeof(buf));
    int idx = 0;
    buf[idx++] = static_cast<uint8_t>(0x10 | ((data.size() >> 8) & 0x0F));
    buf[idx++] = static_cast<uint8_t>(data.size() & 0xFF);
    const int firstLen = qMin(maxFirstData(fd), data.size());
    std::memcpy(buf + idx, data.constData(), static_cast<size_t>(firstLen));
    idx += firstLen;
    int frameLen = idx;
    if (!fd) {
        while (idx < 8)
            buf[idx++] = 0xAA;
        frameLen = 8;
    }
    send(buildFrame(m_cfg.resCanId, buf, frameLen, fd));
    ++sentFrames;

    // ── 连续帧 CF ──
    int offset = firstLen;
    uint8_t sn = 1;
    while (offset < data.size()) {
        std::memset(buf, 0, sizeof(buf));
        idx = 0;
        buf[idx++] = static_cast<uint8_t>(0x20 | (sn & 0x0F));
        const int chunk = qMin(maxConsecutiveData(fd), data.size() - offset);
        std::memcpy(buf + idx, data.constData() + offset, static_cast<size_t>(chunk));
        idx += chunk;
        frameLen = idx;
        if (!fd) {
            while (idx < 8)
                buf[idx++] = 0xAA;
            frameLen = 8;
        }
        send(buildFrame(m_cfg.resCanId, buf, frameLen, fd));
        ++sentFrames;
        offset += chunk;
        sn = static_cast<uint8_t>((sn + 1) & 0x0F);
    }
    return sentFrames;
}

UdsReplyInfo UdsResponder::handleFrame(const VC_Frame &frame,
                                       const std::function<void(const VC_Frame &)> &send)
{
    UdsReplyInfo info;
    QMutexLocker lock(&m_mutex);

    const uint32_t inId = frame.id & 0x1FFFFFFFu;
    if (inId != (m_cfg.reqCanId & 0x1FFFFFFFu))
        return info;
    const int n = qMin<int>(frame.length, 64);
    if (n < 1)
        return info;

    const uint8_t *d = frame.data;

    auto finishRequest = [&](const QByteArray &req) {
        info.request = req;
        QByteArray resp;
        if (!findResponse(req, resp))
            return;
        info.matched = true;
        info.response = resp;
        info.framesSent = sendResponse(resp, send);
    };

    const uint8_t pciType = static_cast<uint8_t>(d[0] >> 4);
    switch (pciType) {
    case 0x0: {
        // 单帧 SF
        int len = 0;
        int start = 1;
        if (d[0] == 0x00 && m_cfg.isFdMode && n >= 2) {
            len = d[1];
            start = 2;
        } else {
            len = d[0] & 0x0F;
        }
        if (len < 1 || start + len > n)
            return info;
        m_rxActive = false;
        m_rxBuf.clear();
        finishRequest(QByteArray(reinterpret_cast<const char *>(d + start), len));
        return info;
    }
    case 0x1: {
        // 首帧 FF：开始多帧请求，并回 FC.Continue
        if (n < 2)
            return info;
        const quint16 total = static_cast<quint16>(((d[0] & 0x0F) << 8) | d[1]);
        const int start = 2;
        if (total < 1) {
            m_rxActive = false;
            return info;
        }
        const int copyLen = qMin<int>(n - start, total);
        m_rxBuf = QByteArray(reinterpret_cast<const char *>(d + start), qMax(0, copyLen));
        m_rxTotal = total;
        m_rxSn = 1;
        m_rxActive = true;
        sendFlowControl(send);
        if (m_rxBuf.size() >= m_rxTotal) {
            m_rxActive = false;
            const QByteArray req = m_rxBuf.left(m_rxTotal);
            m_rxBuf.clear();
            finishRequest(req);
        }
        return info;
    }
    case 0x2: {
        // 连续帧 CF
        if (!m_rxActive)
            return info;
        const uint8_t sn = static_cast<uint8_t>(d[0] & 0x0F);
        if (sn != m_rxSn) {
            m_rxActive = false;
            m_rxBuf.clear();
            return info;
        }
        const int remaining = static_cast<int>(m_rxTotal) - m_rxBuf.size();
        int payload = n - 1;
        if (payload < 0)
            payload = 0;
        if (payload > remaining)
            payload = remaining;
        m_rxBuf.append(reinterpret_cast<const char *>(d + 1), payload);
        m_rxSn = static_cast<uint8_t>((m_rxSn + 1) & 0x0F);
        if (m_rxBuf.size() >= m_rxTotal) {
            m_rxActive = false;
            const QByteArray req = m_rxBuf.left(m_rxTotal);
            m_rxBuf.clear();
            finishRequest(req);
        }
        return info;
    }
    case 0x3:
        // Tester 的流控帧（针对本端多帧响应）：响应端连续发送不等待流控，忽略即可
        return info;
    default:
        return info;
    }
}
