#include "SignalPack.h"

#include <algorithm>
#include <cmath>
#include <cstring>

using namespace as::dbc;

namespace {

void writeBit(QByteArray &data, int bitPos, int bit)
{
    const int byte = bitPos >> 3;
    if (byte < 0 || byte >= data.size())
        return;
    const int mask = 1 << (bitPos & 7);
    unsigned char v = static_cast<unsigned char>(data.at(byte));
    if (bit)
        v = static_cast<unsigned char>(v | mask);
    else
        v = static_cast<unsigned char>(v & ~mask);
    data[byte] = static_cast<char>(v);
}

int readBit(const QByteArray &data, int bitPos)
{
    const int byte = bitPos >> 3;
    if (byte < 0 || byte >= data.size())
        return 0;
    return (static_cast<unsigned char>(data.at(byte)) >> (bitPos & 7)) & 0x01;
}

/// 帧数据长度：经典 CAN 最多 8 字节，CAN FD 最多 64 字节
int payloadSize(const Message &msg)
{
    int len = msg.dlc;
    const int limit = msg.isFd ? 64 : 8;
    if (len <= 0)
        len = limit;
    return std::min(len, limit);
}

} // namespace

namespace sigpack {

double rawFromPhysical(const Signal &signal, double physical)
{
    const double factor = (signal.factor == 0.0) ? 1.0 : signal.factor;
    return (physical - signal.offset) / factor;
}

double physicalFromRaw(const Signal &signal, double raw)
{
    return raw * signal.factor + signal.offset;
}

QString describeRaw(const Signal &signal, quint64 raw)
{
    const QString text = signal.valueTextFor(static_cast<qint64>(raw));
    if (text.isEmpty())
        return QString();
    return text;
}

bool setBits(QByteArray &data, const Signal &signal, quint64 raw)
{
    if (signal.length < 1 || signal.length > 64)
        return false;
    const int totalBits = data.size() * 8;

    if (signal.byteOrder == ByteOrder::LittleEndian) {
        for (int i = 0; i < signal.length; ++i) {
            const int bitPos = signal.startBit + i;
            if (bitPos < 0 || bitPos >= totalBits)
                return false;
            writeBit(data, bitPos, static_cast<int>((raw >> i) & 1ULL));
        }
        return true;
    }

    // Motorola：从最高位开始，按锯齿顺序推进
    int bitPos = signal.startBit;
    for (int i = 0; i < signal.length; ++i) {
        if (bitPos < 0 || bitPos >= totalBits)
            return false;
        writeBit(data, bitPos, static_cast<int>((raw >> (signal.length - 1 - i)) & 1ULL));
        bitPos += ((bitPos & 7) == 0) ? 15 : -1;
    }
    return true;
}

bool getBits(const QByteArray &data, const Signal &signal, quint64 *rawOut)
{
    if (!rawOut || signal.length < 1 || signal.length > 64)
        return false;
    *rawOut = 0;
    const int totalBits = data.size() * 8;

    if (signal.byteOrder == ByteOrder::LittleEndian) {
        for (int i = 0; i < signal.length; ++i) {
            const int bitPos = signal.startBit + i;
            if (bitPos < 0 || bitPos >= totalBits)
                return false;
            if (readBit(data, bitPos))
                *rawOut |= (1ULL << i);
        }
        return true;
    }

    int bitPos = signal.startBit;
    for (int i = 0; i < signal.length; ++i) {
        if (bitPos < 0 || bitPos >= totalBits)
            return false;
        *rawOut = (*rawOut << 1) | quint64(readBit(data, bitPos));
        bitPos += ((bitPos & 7) == 0) ? 15 : -1;
    }
    return true;
}

bool setPhysical(QByteArray &data, const Signal &signal, double physical, bool *outOfRange)
{
    if (outOfRange)
        *outOfRange = false;

    if (signal.isFloat()) {
        quint64 raw = 0;
        if (signal.valueType == 1) {
            const float f = static_cast<float>(physical);
            uint32_t bits = 0;
            std::memcpy(&bits, &f, sizeof(bits));
            raw = bits;
        } else {
            const double d = physical;
            std::memcpy(&raw, &d, sizeof(raw));
        }
        return setBits(data, signal, raw);
    }

    const double rawValue = rawFromPhysical(signal, physical);
    if (!std::isfinite(rawValue))
        return false;

    const bool signedSignal = signal.isSigned && signal.length > 1;
    double lo = 0.0;
    double hi = 0.0;
    if (signedSignal) {
        lo = -std::ldexp(1.0, signal.length - 1);
        hi = std::ldexp(1.0, signal.length - 1) - 1.0;
    } else {
        lo = 0.0;
        hi = std::ldexp(1.0, std::min(signal.length, 63)) - 1.0;
    }

    double clipped = std::llround(rawValue);
    if (clipped < lo) {
        clipped = lo;
        if (outOfRange)
            *outOfRange = true;
    } else if (clipped > hi) {
        clipped = hi;
        if (outOfRange)
            *outOfRange = true;
    }

    // 负值转补码，再按位宽截断
    quint64 raw = static_cast<quint64>(static_cast<qint64>(clipped));
    if (signal.length < 64)
        raw &= ((1ULL << signal.length) - 1ULL);

    return setBits(data, signal, raw);
}

double rawToPhysical(const Signal &signal, quint64 raw)
{
    if (signal.isFloat()) {
        if (signal.valueType == 1) {
            const uint32_t bits = static_cast<uint32_t>(raw & 0xFFFFFFFFULL);
            float f = 0.0f;
            std::memcpy(&f, &bits, sizeof(f));
            return static_cast<double>(f);
        }
        double d = 0.0;
        std::memcpy(&d, &raw, sizeof(d));
        return d;
    }

    if (signal.isSigned && signal.length > 1 && signal.length < 64) {
        const quint64 signBit = 1ULL << (signal.length - 1);
        if ((raw & signBit) != 0) {
            const quint64 extended = raw | (~0ULL << signal.length);
            return physicalFromRaw(signal, static_cast<double>(static_cast<qint64>(extended)));
        }
    }
    return physicalFromRaw(signal, static_cast<double>(raw));
}

bool readPhysical(const QByteArray &data, const Signal &signal, double *physical)
{
    quint64 raw = 0;
    if (!physical || !getBits(data, signal, &raw))
        return false;
    *physical = rawToPhysical(signal, raw);
    return true;
}

QByteArray buildPayload(const Message &msg, const QHash<QString, double> &physicalValues)
{
    QByteArray data(payloadSize(msg), '\0');

    // 多路复用：选择子已给出时，只拼装与选择值匹配的子信号
    bool hasSelector = false;
    quint64 selectorRaw = 0;
    if (const Signal *mux = msg.multiplexer()) {
        const auto it = physicalValues.constFind(mux->name);
        if (it != physicalValues.constEnd()) {
            hasSelector = true;
            selectorRaw = static_cast<quint64>(
                static_cast<qint64>(std::llround(rawFromPhysical(*mux, it.value()))));
        }
    }

    for (const Signal &signal : msg.signalList) {
        if (signal.isMuxChild()) {
            if (!hasSelector)
                continue;
            if (static_cast<quint64>(signal.multiplexValue) != selectorRaw)
                continue;
        }
        const auto it = physicalValues.constFind(signal.name);
        const double value = (it != physicalValues.constEnd()) ? it.value() : 0.0;
        setPhysical(data, signal, value);
    }
    return data;
}

} // namespace sigpack
