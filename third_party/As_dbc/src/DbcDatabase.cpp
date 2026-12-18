#include "dbc/DbcDatabase.h"

// dbcppp 只在 .cpp 内出现，公共头保持干净
#include <dbcppp/Message.h>
#include <dbcppp/Network.h>
#include <dbcppp/Node.h>
#include <dbcppp/Signal.h>
#include <dbcppp/ValueEncodingDescription.h>

#include <QFile>
#include <QStringList>

#include <cmath>
#include <cstring>
#include <iostream>
#include <sstream>
#include <string>
#include <utility>
#include <variant>

namespace as::dbc {
namespace {

constexpr quint32 kExtendedFlagMask = 0x80000000u;  ///< DBC 原文中扩展帧的标志位
constexpr quint32 kIdMask           = 0x1FFFFFFFu;  ///< 去掉标志位后的真实 CAN ID
constexpr int     kMaxFrameBytes    = 64;           ///< CAN FD 上限；dbcppp 要求缓冲区至少 8 字节

using dbcppp::IAttribute;
using dbcppp::IMessage;
using dbcppp::INetwork;
using dbcppp::ISignal;

quint32 indexKey(quint32 id, bool isExtended)
{
    return id | (isExtended ? kExtendedFlagMask : 0u);
}

QString fromStd(const std::string &s)
{
    return QString::fromUtf8(s.data(), int(s.size()));
}

/*!
 * \brief 位域是否落在实际数据长度内
 *
 * dbcppp 的 ISignal::Decode() 要求缓冲区至少 8 字节，且不做长度校验。
 * 为了保持"数据比 DLC 短 → 该信号无效"的语义（而不是把补零当成 0），
 * 解码前先按真实长度判断一次。
 */
bool bitRangeFits(int startBit, int length, ByteOrder order, int len)
{
    if (startBit < 0 || length <= 0 || len <= 0)
        return false;
    if (order == ByteOrder::LittleEndian)
        return (startBit + length - 1) / 8 < len;

    // Motorola：沿锯齿位序走一遍，看最后一位落在哪个字节
    int bitPos = startBit;
    int lastPos = startBit;
    for (int i = 0; i < length; ++i) {
        lastPos = bitPos;
        bitPos += ((bitPos & 7) == 0) ? 15 : -1;
    }
    return (lastPos >> 3) < len;
}

/// 读取报文的整数型属性（BA_），未定义返回 fallback
int intAttributeOf(const IMessage &msg, const char *name, int fallback)
{
    for (const IAttribute &attr : msg.AttributeValues()) {
        if (attr.Name() != name)
            continue;
        if (const auto *i = std::get_if<int64_t>(&attr.Value()))
            return int(*i);
        if (const auto *d = std::get_if<double>(&attr.Value()))
            return int(std::lround(*d));
    }
    return fallback;
}

Signal buildSignal(const ISignal &src)
{
    Signal sig;
    sig.name     = fromStd(src.Name());
    sig.startBit = int(src.StartBit());
    sig.length   = int(src.BitSize());
    sig.byteOrder = (src.ByteOrder() == ISignal::EByteOrder::LittleEndian)
                        ? ByteOrder::LittleEndian
                        : ByteOrder::BigEndian;
    sig.isSigned = (src.ValueType() == ISignal::EValueType::Signed);
    sig.factor   = src.Factor();
    sig.offset   = src.Offset();
    sig.minimum  = src.Minimum();
    sig.maximum  = src.Maximum();
    sig.unit     = fromStd(src.Unit());
    sig.comment  = fromStd(src.Comment());

    switch (src.ExtendedValueType()) {
    case ISignal::EExtendedValueType::Float:  sig.valueType = 1; break;
    case ISignal::EExtendedValueType::Double: sig.valueType = 2; break;
    case ISignal::EExtendedValueType::Integer: sig.valueType = 0; break;
    }

    switch (src.MultiplexerIndicator()) {
    case ISignal::EMultiplexer::MuxSwitch:
        sig.isMultiplexer = true;
        break;
    case ISignal::EMultiplexer::MuxValue:
        sig.multiplexValue = int(src.MultiplexerSwitchValue());
        break;
    case ISignal::EMultiplexer::NoMux:
        break;
    }

    for (const std::string &receiver : src.Receivers()) {
        if (receiver != "Vector__XXX")
            sig.receivers << fromStd(receiver);
    }

    for (const auto &vd : src.ValueEncodingDescriptions())
        sig.valueDescriptions.append(ValueDescription{vd.Value(), fromStd(vd.Description())});

    return sig;
}

Message buildMessage(const IMessage &src)
{
    Message msg;
    const quint64 raw = src.Id();
    msg.rawId      = quint32(raw & 0xFFFFFFFFull);
    msg.isExtended = (msg.rawId & kExtendedFlagMask) != 0;
    msg.id         = msg.rawId & kIdMask;
    if (!msg.isExtended && msg.id > 0x7FFu) {   // 漏写扩展标志的 29 位 ID
        msg.isExtended = true;
        msg.id &= kIdMask;
    }

    msg.name   = fromStd(src.Name());
    msg.dlc    = int(src.MessageSize());
    msg.sender = fromStd(src.Transmitter());
    if (msg.sender == QLatin1String("Vector__XXX"))
        msg.sender.clear();

    msg.comment     = fromStd(src.Comment());
    msg.cycleTimeMs = intAttributeOf(src, "GenMsgCycleTime", -1);

    const int vframe = intAttributeOf(src, "VFrameFormat", -1);
    msg.isFd = (vframe == 14 || vframe == 15);   // 14=CAN_FD_STANDARD 15=CAN_FD_EXTENDED

    for (const ISignal &s : src.Signals())
        msg.signalList.append(buildSignal(s));

    return msg;
}

/*!
 * \brief 临时接管 std::cerr/std::cout
 *
 * dbcppp 的语法错误直接写到 std::cerr（形如 "In line 75: Error! Expecting: eoi"），
 * 警告写到 std::cout。GUI 程序没有控制台，这里把它们收进 stringstream，
 * 既能给用户一条可读的错误信息，也避免污染调试输出。
 */
class ScopedStreamCapture
{
public:
    ScopedStreamCapture(std::ostream &first, std::ostream &second, std::ostringstream &sink)
        : m_first(first)
        , m_second(second)
        , m_oldFirst(first.rdbuf(sink.rdbuf()))
        , m_oldSecond(second.rdbuf(sink.rdbuf()))
    {}

    ~ScopedStreamCapture()
    {
        m_first.rdbuf(m_oldFirst);
        m_second.rdbuf(m_oldSecond);
    }

    ScopedStreamCapture(const ScopedStreamCapture &) = delete;
    ScopedStreamCapture &operator=(const ScopedStreamCapture &) = delete;

private:
    std::ostream &m_first;
    std::ostream &m_second;
    std::streambuf *m_oldFirst;
    std::streambuf *m_oldSecond;
};

QString summariseDiagnostics(const std::string &text)
{
    QStringList lines;
    const QStringList raw = QString::fromUtf8(text.c_str(), int(text.size()))
                                .split(QLatin1Char('\n'));
    for (const QString &line : raw) {
        const QString trimmed = line.trimmed();
        if (!trimmed.isEmpty())
            lines << trimmed;
    }
    if (lines.isEmpty())
        return QString();

    // 首行是出错位置，次行是期望的语法片段
    QString summary = lines.mid(0, qMin(2, int(lines.size()))).join(QLatin1Char(' '));
    if (summary.size() > 240)
        summary = summary.left(240) + QStringLiteral("…");
    return summary;
}

/*!
 * \brief 统计以某个关键字开头的语句条数（跳过 NS_ 关键字清单块）
 *
 * dbcppp 会解析 SG_MUL_VAL_ / VAL_TABLE_，但 DbcTypes 没有为它们建模，
 * 这里统计出来放进 ParseStats::unhandled，让界面如实提示"已解析但未展示"。
 */
int countStatements(const QString &text, const char *keyword)
{
    int count = 0;
    bool inNamespaceBlock = false;
    const QLatin1String needle(keyword);

    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &rawLine : lines) {
        const QString line = rawLine.trimmed();
        if (line.isEmpty())
            continue;
        if (inNamespaceBlock) {
            if (line.startsWith(QLatin1String("BS_")))
                inNamespaceBlock = false;
            continue;
        }
        if (line.startsWith(QLatin1String("NS_"))) {
            inNamespaceBlock = true;
            continue;
        }
        if (line.startsWith(needle))
            ++count;
    }
    return count;
}

/// 解码非浮点信号时，把原始位模式翻成数值（dbcppp 已做符号扩展）
DecodedSignal decodeWithDbcppp(const ISignal &sig, const quint8 *buffer)
{
    DecodedSignal out;
    out.name        = fromStd(sig.Name());
    out.unit        = fromStd(sig.Unit());
    out.muxSelector = (sig.MultiplexerIndicator() == ISignal::EMultiplexer::MuxSwitch);
    out.muxChild    = (sig.MultiplexerIndicator() == ISignal::EMultiplexer::MuxValue);

    const ISignal::raw_t bits = sig.Decode(buffer);

    switch (sig.ExtendedValueType()) {
    case ISignal::EExtendedValueType::Float: {
        const quint32 raw32 = quint32(bits);
        float f = 0.0f;
        std::memcpy(&f, &raw32, sizeof(f));
        out.raw = double(f);
        break;
    }
    case ISignal::EExtendedValueType::Double: {
        double d = 0.0;
        std::memcpy(&d, &bits, sizeof(d));
        out.raw = d;
        break;
    }
    case ISignal::EExtendedValueType::Integer: {
        out.raw = (sig.ValueType() == ISignal::EValueType::Signed) ? double(qint64(bits))
                                                                   : double(bits);
        for (const auto &vd : sig.ValueEncodingDescriptions()) {
            if (vd.Value() == qint64(out.raw)) {
                out.valueText = fromStd(vd.Description());
                break;
            }
        }
        break;
    }
    }

    out.physical = sig.RawToPhys(bits);
    return out;
}

} // namespace

// ══════════════════════════════════════════════════════════════
//  生命周期
// ══════════════════════════════════════════════════════════════

DbcDatabase::DbcDatabase() = default;

DbcDatabase::~DbcDatabase() = default;   // unique_ptr<INetwork> 需要在此处看到完整类型

void DbcDatabase::resetState()
{
    m_network.reset();
    m_version.clear();
    m_lastError.clear();
    m_nodes.clear();
    m_messages.clear();
    m_extIndex.clear();
    m_index.clear();
    m_stats = ParseStats();
    m_loaded = false;
}

void DbcDatabase::clear()
{
    resetState();
    m_filePath.clear();
}

// ══════════════════════════════════════════════════════════════
//  解析
// ══════════════════════════════════════════════════════════════

bool DbcDatabase::loadFromFile(const QString &filePath)
{
    resetState();
    m_filePath = filePath;

    QFile file(filePath);
    if (!file.exists()) {
        m_lastError = QStringLiteral("文件不存在：%1").arg(filePath);
        return false;
    }
    if (!file.open(QIODevice::ReadOnly)) {
        m_lastError = QStringLiteral("无法打开文件：%1").arg(file.errorString());
        return false;
    }
    QByteArray raw = file.readAll();
    file.close();

    if (raw.isEmpty()) {
        m_lastError = QStringLiteral("文件内容为空");
        return false;
    }

    // ── 1. 编码归一 ──
    // dbcppp 只按字节处理，注释等字符串会原样进内存；统一成 UTF-8 后
    // 取字符串时直接 fromUtf8 即可。GBK 文件（部分国产工具导出）退回本地编码。
    if (raw.startsWith("\xEF\xBB\xBF"))
        raw.remove(0, 3);                      // UTF-8 BOM 会挡住 VERSION 关键字
    if (QString::fromUtf8(raw).contains(QChar::ReplacementCharacter)) {
        const QString local = QString::fromLocal8Bit(raw);
        if (!local.contains(QChar::ReplacementCharacter))
            raw = local.toUtf8();
    }
    const QString text = QString::fromUtf8(raw);

    // ── 2. 交给 dbcppp 解析 ──
    std::istringstream stream(std::string(raw.constData(), size_t(raw.size())));
    std::ostringstream diagnostics;
    std::unique_ptr<INetwork> network;
    {
        ScopedStreamCapture capture(std::cerr, std::cout, diagnostics);
        network = INetwork::LoadDBCFromIs(stream);
    }

    if (!network) {
        const QString detail = summariseDiagnostics(diagnostics.str());
        m_lastError = detail.isEmpty() ? QStringLiteral("DBC 解析失败：文件格式无法识别")
                                       : QStringLiteral("DBC 解析失败：%1").arg(detail);
        return false;
    }
    if (network->Messages_Size() == 0) {
        m_lastError = QStringLiteral("未解析到任何报文（BO_ 定义），文件可能不是 DBC 或格式不完整");
        return false;
    }

    // ── 3. 映射成 Qt 值类型 ──
    m_network = std::move(network);
    m_version = fromStd(m_network->Version());

    for (const auto &node : m_network->Nodes()) {
        const QString name = fromStd(node.Name());
        if (!name.isEmpty())
            m_nodes << name;
    }
    m_nodes.removeDuplicates();

    const int total = int(m_network->Messages_Size());
    m_messages.reserve(total);
    m_extIndex.reserve(total);

    for (int i = 0; i < total; ++i) {
        Message msg = buildMessage(m_network->Messages_Get(size_t(i)));
        const quint32 key = indexKey(msg.id, msg.isExtended);
        if (m_index.contains(key)) {
            m_stats.duplicateIdCount++;        // 重复 ID：保留首条，与旧行为一致
            continue;
        }
        m_index.insert(key, m_messages.size());
        m_messages.append(msg);
        m_extIndex.append(i);
    }
    if (m_messages.isEmpty()) {
        m_lastError = QStringLiteral("未解析到任何报文（BO_ 定义），文件可能不是 DBC 或格式不完整");
        m_network.reset();
        return false;
    }

    // ── 4. 统计 ──
    m_stats.messageCount = m_messages.size();
    m_stats.signalCount  = 0;
    for (const Message &msg : std::as_const(m_messages))
        m_stats.signalCount += msg.signalList.size();

    m_stats.statementCount = 0;
    const QStringList lines = text.split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        if (!line.trimmed().isEmpty())
            ++m_stats.statementCount;
    }

    if (const int n = countStatements(text, "SG_MUL_VAL_"); n > 0)
        m_stats.unhandled[QStringLiteral("SG_MUL_VAL_（扩展多路复用范围）")] = n;
    if (const int n = countStatements(text, "VAL_TABLE_"); n > 0)
        m_stats.unhandled[QStringLiteral("VAL_TABLE_（具名值表）")] = n;

    m_loaded = true;
    return true;
}

// ══════════════════════════════════════════════════════════════
//  查询
// ══════════════════════════════════════════════════════════════

const Message *DbcDatabase::messageAt(int index) const
{
    if (index < 0 || index >= m_messages.size())
        return nullptr;
    return &m_messages.at(index);
}

int DbcDatabase::messageIndexById(quint32 id, bool isExtended) const
{
    const auto it = m_index.constFind(indexKey(id, isExtended));
    if (it != m_index.constEnd())
        return it.value();
    const auto alt = m_index.constFind(indexKey(id, !isExtended));
    if (alt != m_index.constEnd())
        return alt.value();
    return -1;
}

const Message *DbcDatabase::messageById(quint32 id, bool isExtended) const
{
    const int idx = messageIndexById(id, isExtended);
    return idx >= 0 ? &m_messages.at(idx) : nullptr;
}

int DbcDatabase::extIndexOf(quint32 id, bool isExtended) const
{
    const int idx = messageIndexById(id, isExtended);
    if (idx < 0 || idx >= m_extIndex.size())
        return -1;
    return m_extIndex.at(idx);
}

const IMessage *DbcDatabase::externalMessage(quint32 id, bool isExtended) const
{
    if (!m_network)
        return nullptr;
    const int ext = extIndexOf(id, isExtended);
    if (ext < 0)
        return nullptr;
    return &m_network->Messages_Get(size_t(ext));
}

// ══════════════════════════════════════════════════════════════
//  解码
// ══════════════════════════════════════════════════════════════

bool DbcDatabase::extractRawBits(const quint8 *data, int len, const Signal &signal, quint64 *rawOut)
{
    if (rawOut == nullptr)
        return false;
    *rawOut = 0;
    if (data == nullptr || len <= 0 || signal.length <= 0 || signal.length > 64 || signal.startBit < 0)
        return false;
    if (!bitRangeFits(signal.startBit, signal.length, signal.byteOrder, len))
        return false;

    quint64 value = 0;
    if (signal.byteOrder == ByteOrder::LittleEndian) {
        // Intel：startBit 是最低位，位序在字节内递增
        for (int i = 0; i < signal.length; ++i) {
            const int bitPos = signal.startBit + i;
            if ((data[bitPos >> 3] >> (bitPos & 7)) & 0x01)
                value |= (1ULL << i);
        }
    } else {
        // Motorola：startBit 是最高位，字节内 7→0 后跳到下一字节的 bit7
        int bitPos = signal.startBit;
        for (int i = 0; i < signal.length; ++i) {
            value = (value << 1) | quint64((data[bitPos >> 3] >> (bitPos & 7)) & 0x01);
            bitPos += ((bitPos & 7) == 0) ? 15 : -1;
        }
    }

    *rawOut = value;
    return true;
}

DecodeResult DbcDatabase::decode(quint32 id, bool isExtended, const quint8 *data, int len) const
{
    DecodeResult result;
    result.id         = id;
    result.isExtended = isExtended;

    const Message *msg = messageById(id, isExtended);
    if (msg == nullptr) {
        result.error = QStringLiteral("DBC 中未定义 ID 为 0x%1 的报文")
                           .arg(QStringLiteral("%1").arg(id, 8, 16, QLatin1Char('0')).toUpper());
        return result;
    }
    return decode(*msg, data, len);
}

DecodeResult DbcDatabase::decode(quint32 id, bool isExtended, const QByteArray &data) const
{
    return decode(id, isExtended, reinterpret_cast<const quint8 *>(data.constData()), int(data.size()));
}

DecodeResult DbcDatabase::decode(const Message &msg, const QByteArray &data) const
{
    return decode(msg, reinterpret_cast<const quint8 *>(data.constData()), int(data.size()));
}

DecodeResult DbcDatabase::decode(const Message &msg, const quint8 *data, int len) const
{
    DecodeResult result;
    result.messageName = msg.name;
    result.id          = msg.id;
    result.isExtended  = msg.isExtended;
    result.dlc         = msg.dlc;

    if (data == nullptr || len <= 0) {
        result.error = QStringLiteral("报文数据为空");
        return result;
    }

    const IMessage *external = externalMessage(msg.id, msg.isExtended);
    if (external == nullptr) {
        result.error = QStringLiteral("内部索引失效：报文 %1 不属于当前 DBC").arg(msg.name);
        return result;
    }

    // dbcppp 的 Decode() 不做长度校验且要求缓冲区至少 8 字节，这里补零到 64 字节；
    // 真正的"数据不够长"由下面的 bitRangeFits() 判断，避免把补零解成 0
    quint8 buffer[kMaxFrameBytes] = {0};
    const int copyLen = qMin(len, kMaxFrameBytes);
    std::memcpy(buffer, data, size_t(copyLen));

    // 多路复用：先解选择子，再决定哪些子信号参与
    qint64 muxValue = -1;
    if (const ISignal *mux = external->MuxSignal()) {
        const ByteOrder order = (mux->ByteOrder() == ISignal::EByteOrder::LittleEndian)
                                    ? ByteOrder::LittleEndian
                                    : ByteOrder::BigEndian;
        if (bitRangeFits(int(mux->StartBit()), int(mux->BitSize()), order, copyLen))
            muxValue = qint64(mux->Decode(buffer));   // dbcppp 已按有无符号做符号扩展
    }

    result.signalValues.reserve(int(external->Signals_Size()));
    for (const ISignal &sig : external->Signals()) {
        if (sig.MultiplexerIndicator() == ISignal::EMultiplexer::MuxValue
            && (muxValue < 0 || qint64(sig.MultiplexerSwitchValue()) != muxValue)) {
            continue;
        }

        const ByteOrder order = (sig.ByteOrder() == ISignal::EByteOrder::LittleEndian)
                                    ? ByteOrder::LittleEndian
                                    : ByteOrder::BigEndian;
        if (!bitRangeFits(int(sig.StartBit()), int(sig.BitSize()), order, copyLen)) {
            DecodedSignal invalid;
            invalid.name        = fromStd(sig.Name());
            invalid.unit        = fromStd(sig.Unit());
            invalid.muxSelector = (sig.MultiplexerIndicator() == ISignal::EMultiplexer::MuxSwitch);
            invalid.muxChild    = (sig.MultiplexerIndicator() == ISignal::EMultiplexer::MuxValue);
            invalid.valid       = false;
            invalid.valueText   = QStringLiteral("位域超出数据长度");
            result.signalValues.append(invalid);
            continue;
        }

        result.signalValues.append(decodeWithDbcppp(sig, buffer));
    }

    result.ok = true;
    return result;
}

} // namespace as::dbc
