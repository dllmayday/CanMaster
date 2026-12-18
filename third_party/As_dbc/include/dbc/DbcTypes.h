#ifndef AS_DBC_TYPES_H
#define AS_DBC_TYPES_H

#include <QString>
#include <QStringList>
#include <QVector>

/*!
 * \file DbcTypes.h
 * \brief DBC 文件的纯数据模型（不依赖 QObject，可跨线程只读共享）
 *
 * 这里只描述"DBC 里写了什么"，不含解析与解码逻辑；
 * 解析/解码见 DbcDatabase。
 */
namespace as::dbc {

/// 信号字节序：DBC 中 @1 = Intel（小端），@0 = Motorola（大端）
enum class ByteOrder {
    LittleEndian,   ///< @1 Intel，startBit 为最低位
    BigEndian       ///< @0 Motorola，startBit 为最高位（sawtooth 位序）
};

/// VAL_ 定义的值表条目（枚举/状态描述）
struct ValueDescription {
    qint64  value = 0;
    QString text;
};

/*!
 * \brief 单个信号定义
 */
struct Signal {
    QString     name;
    int         startBit  = 0;                      ///< 起始位（Intel 为 LSB 位序，Motorola 为 MSB 位序）
    int         length    = 1;                      ///< 位长度（1..64）
    ByteOrder   byteOrder = ByteOrder::LittleEndian;
    bool        isSigned  = false;                  ///< DBC 中的 "+" / "-"
    double      factor    = 1.0;
    double      offset    = 0.0;
    double      minimum   = 0.0;
    double      maximum   = 0.0;
    QString     unit;                               ///< 物理单位，如 "degC"、"mA"
    QStringList receivers;                          ///< 接收节点（已剔除 Vector__XXX）
    QString     comment;                            ///< CM_ SG_ 注释

    bool    isMultiplexer  = false;                 ///< SG_ xxx M  —— 多路复用选择子
    int     multiplexValue = -1;                    ///< SG_ xxx mN —— 属于选择值 N 的子信号
    int     valueType      = 0;                     ///< SIG_VALTYPE_：0 整型 / 1 float32 / 2 float64

    QVector<ValueDescription> valueDescriptions;    ///< VAL_ 值表

    bool isBigEndian() const { return byteOrder == ByteOrder::BigEndian; }
    bool isFloat() const { return valueType == 1 || valueType == 2; }
    bool isMuxChild() const { return multiplexValue >= 0; }

    /// 类型文案：unsigned / signed / float / double
    QString typeText() const
    {
        if (valueType == 1)
            return QStringLiteral("float");
        if (valueType == 2)
            return QStringLiteral("double");
        return isSigned ? QStringLiteral("signed") : QStringLiteral("unsigned");
    }

    /// 位布局文案，例如 "0|4 Intel"
    QString layoutText() const
    {
        return QStringLiteral("%1|%2 %3")
            .arg(startBit)
            .arg(length)
            .arg(isBigEndian() ? QStringLiteral("Motorola") : QStringLiteral("Intel"));
    }

    /// 原始值 → 物理值
    double toPhysical(double raw) const { return raw * factor + offset; }

    /// 值表查表（按原始整数值匹配），未命中返回空串
    QString valueTextFor(qint64 raw) const
    {
        for (const ValueDescription &vd : valueDescriptions) {
            if (vd.value == raw)
                return vd.text;
        }
        return QString();
    }
};

/*!
 * \brief 单条报文定义
 */
struct Message {
    quint32     rawId      = 0;                     ///< DBC 原文 ID（扩展帧带 0x80000000 标志）
    quint32     id         = 0;                     ///< 实际 CAN ID（已去掉标志位）
    bool        isExtended = false;                 ///< 29 位扩展帧
    bool        isFd       = false;                 ///< BA_ "VFrameFormat" 为 CAN FD
    QString     name;
    int         dlc        = 8;
    QString     sender;                             ///< 发送节点
    QString     comment;                            ///< CM_ BO_ 注释
    int         cycleTimeMs = -1;                   ///< BA_ "GenMsgCycleTime"，未定义则 -1
    QVector<Signal> signalList;                     ///< 注意：不能叫 signals，Qt 已有同名宏

    /// "0x321" / "0x18FF17DB"
    QString idText() const
    {
        const int width = isExtended ? 8 : 3;
        return QStringLiteral("0x")
            + QStringLiteral("%1").arg(id, width, 16, QLatin1Char('0')).toUpper();
    }

    /// 多路复用选择子（没有则返回 nullptr）
    const Signal *multiplexer() const
    {
        for (const Signal &s : signalList) {
            if (s.isMultiplexer)
                return &s;
        }
        return nullptr;
    }

    const Signal *findSignal(const QString &name) const
    {
        for (const Signal &s : signalList) {
            if (s.name == name)
                return &s;
        }
        return nullptr;
    }
};

/*!
 * \brief 解码出来的单个信号值
 */
struct DecodedSignal {
    QString name;
    QString unit;
    double  raw      = 0.0;     ///< 原始值（已做符号扩展 / 浮点重解释）
    double  physical = 0.0;     ///< 物理值 = raw * factor + offset
    QString valueText;          ///< 值表描述，未命中为空
    bool    muxSelector = false;
    bool    muxChild    = false;
    bool    valid       = true; ///< false 表示位域超出数据长度等异常
};

/*!
 * \brief 一次解码的完整结果
 */
struct DecodeResult {
    bool    ok = false;
    QString error;
    QString messageName;
    quint32 id         = 0;
    bool    isExtended = false;
    int     dlc        = 0;
    QVector<DecodedSignal> signalValues;
};

/// 数值格式化：去掉多余尾零，0 统一显示为 "0"
inline QString formatNumber(double v)
{
    if (v != v)                     // NaN
        return QStringLiteral("—");
    if (v == 0.0)
        return QStringLiteral("0");
    int decimals = (v > -1.0 && v < 1.0) ? 6 : 3;
    QString s = QString::number(v, 'f', decimals);
    if (s.contains(QLatin1Char('.'))) {
        while (s.endsWith(QLatin1Char('0')))
            s.chop(1);
        if (s.endsWith(QLatin1Char('.')))
            s.chop(1);
    }
    if (s == QLatin1String("-0"))
        s = QStringLiteral("0");
    return s;
}

} // namespace as::dbc

#endif // AS_DBC_TYPES_H
