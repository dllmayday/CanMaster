#include "TraceModel.h"

#include <QBrush>
#include <QColor>
#include <QFont>

namespace {
constexpr double kResponseWindowMs = 5000.0;

quint32 frameKey(const TraceFrame &frame)
{
    return frame.id | (frame.extended ? 0x80000000u : 0u);
}
} // namespace

TraceModel::TraceModel(QObject *parent) : QAbstractTableModel(parent) {}

int TraceModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}

int TraceModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

QVariant TraceModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return QVariant();

    const TraceFrame &frame = m_rows.at(index.row());

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case ColSeq:        return frame.seq;
        case ColTime:       return frame.timeText();
        case ColChannel:    return frame.channel;
        case ColId:         return frame.idText();
        case ColFrameType:  return frame.typeText();
        case ColCanType:    return frame.canTypeText();
        case ColDirection:  return frame.dirText();
        case ColLength:     return frame.length;
        case ColData:       return frame.dataText();
        case ColResponseMs: return frame.responseText();
        case ColPeriodMs:   return frame.periodText();
        default:            return QVariant();
        }
    }

    if (role == Qt::TextAlignmentRole) {
        switch (index.column()) {
        case ColSeq:
        case ColLength:
        case ColResponseMs:
        case ColPeriodMs:
            return QVariant(int(Qt::AlignRight | Qt::AlignVCenter));
        case ColDirection:
            return QVariant(int(Qt::AlignHCenter | Qt::AlignVCenter));
        default:
            break;
        }
        return QVariant();
    }

    if (role == Qt::ForegroundRole && frame.dir == FrameDirection::Tx)
        return QBrush(QColor(0x1B, 0x5E, 0x20));

    if (role == Qt::FontRole && frame.dir == FrameDirection::Tx) {
        QFont font;
        font.setBold(true);
        return font;
    }

    if (role == Qt::ToolTipRole && index.column() == ColData)
        return frame.dataText();

    return QVariant();
}

QVariant TraceModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return QVariant();
    switch (section) {
    case ColSeq:        return QStringLiteral("序号");
    case ColTime:       return QStringLiteral("时间标识");
    case ColChannel:    return QStringLiteral("源通道");
    case ColId:         return QStringLiteral("帧ID");
    case ColFrameType:  return QStringLiteral("帧类型");
    case ColCanType:    return QStringLiteral("CAN类型");
    case ColDirection:  return QStringLiteral("方向");
    case ColLength:     return QStringLiteral("长度");
    case ColData:       return QStringLiteral("数据");
    case ColResponseMs: return QStringLiteral("响应时间(ms)");
    case ColPeriodMs:   return QStringLiteral("周期(ms)");
    default:            return QVariant();
    }
}

void TraceModel::setMaxRows(int rows)
{
    m_maxRows = qMax(100, rows);
}

void TraceModel::clearFrames()
{
    if (m_rows.isEmpty())
        return;
    beginResetModel();
    m_rows.clear();
    m_rows.squeeze();
    m_lastSeenUs.clear();
    m_pendingTxUs.clear();
    m_lastTimestampUs = 0;
    endResetModel();
}

void TraceModel::appendFrames(const QVector<TraceFrame> &frames)
{
    if (frames.isEmpty())
        return;

    QVector<TraceFrame> prepared = frames;   // 就地补充派生列

    for (TraceFrame &frame : prepared) {
        const quint32 key = frameKey(frame);
        const auto seen = m_lastSeenUs.constFind(key);
        if (seen != m_lastSeenUs.constEnd() && frame.timestampUs >= seen.value())
            frame.periodMs = double(frame.timestampUs - seen.value()) / 1000.0;
        m_lastSeenUs.insert(key, frame.timestampUs);

        if (frame.dir == FrameDirection::Tx) {
            m_pendingTxUs.append(frame.timestampUs);
            if (m_pendingTxUs.size() > 64)
                m_pendingTxUs.removeFirst();
        } else if (!m_pendingTxUs.isEmpty()) {
            const qint64 txUs = m_pendingTxUs.constLast();
            const double delta = double(frame.timestampUs - txUs) / 1000.0;
            if (delta >= 0.0 && delta <= kResponseWindowMs) {
                frame.responseMs = delta;
                m_pendingTxUs.removeLast();
            }
        }
        m_lastTimestampUs = qMax(m_lastTimestampUs, frame.timestampUs);
    }

    const int first = m_rows.size();
    beginInsertRows(QModelIndex(), first, first + prepared.size() - 1);
    m_rows.append(prepared);
    endInsertRows();

    trim();
    emit rowsAppended(first, prepared.size());
}

void TraceModel::trim()
{
    if (m_rows.size() <= m_maxRows)
        return;

    const int drop = qMax(1, m_maxRows / 10);
    const int count = qMin(drop, m_rows.size() - m_maxRows + drop);
    beginRemoveRows(QModelIndex(), 0, count - 1);
    m_rows.remove(0, count);
    endRemoveRows();
}
