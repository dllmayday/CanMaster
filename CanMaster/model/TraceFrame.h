#ifndef CANMASTER_MODEL_TRACEFRAME_H
#define CANMASTER_MODEL_TRACEFRAME_H

#include <QByteArray>
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QtGlobal>

/// 报文方向：总线上收到的为 Rx，本机发出的为 Tx
enum class FrameDirection { Rx, Tx };

/*!
 * \brief 一条被记录下来的总线报文（CAN 视图与 DBC 视图共用的数据单元）
 *
 * 只放"事实"，不含任何界面文案以外的逻辑，方便模型层直接复用。
 */
struct TraceFrame
{
    quint64        seq = 0;            ///< 全局递增序号（CAN 视图"序号"列）
    qint64         timestampUs = 0;    ///< 记录时刻（自纪元，微秒）
    quint32        id = 0;
    bool           extended = false;   ///< 29 位扩展帧
    bool           fd = false;         ///< CAN FD
    bool           remote = false;     ///< 远程帧（RTR）
    FrameDirection dir = FrameDirection::Rx;
    int            length = 0;
    QByteArray     data;
    QString        channel;            ///< 源通道（虚拟总线名）
    double         responseMs = -1.0;  ///< Rx：与最近一条未配对 Tx 的间隔；Tx 行不使用
    double         periodMs = -1.0;    ///< 与同 ID 同方向上一帧的间隔

    QString idText() const { return QStringLiteral("0x%1").arg(id, 0, 16).toUpper(); }

    QString typeText() const { return extended ? QStringLiteral("扩展帧") : QStringLiteral("标准帧"); }

    QString canTypeText() const { return fd ? QStringLiteral("CAN FD") : QStringLiteral("CAN"); }

    QString dirText() const { return dir == FrameDirection::Tx ? QStringLiteral("Tx") : QStringLiteral("Rx"); }

    QString dataText() const
    {
        return QString::fromLatin1(data.toHex(' ')).toUpper();
    }

    QString timeText() const
    {
        return QDateTime::fromMSecsSinceEpoch(timestampUs / 1000)
            .toString(QStringLiteral("hh:mm:ss.zzz"));
    }

    QString responseText() const
    {
        if (responseMs < 0.0)
            return QString();
        return QString::number(responseMs, 'f', 3);
    }

    QString periodText() const
    {
        if (periodMs < 0.0)
            return QString();
        return QString::number(periodMs, 'f', 1);
    }
};

#endif // CANMASTER_MODEL_TRACEFRAME_H
