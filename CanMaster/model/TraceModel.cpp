#include "TraceModel.h"

#include <QBrush>
#include <QColor>
#include <QFont>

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
        default:            return QVariant();
        }
    }

    if (role == Qt::TextAlignmentRole) {
        switch (index.column()) {
        // case ColSeq:
        // case ColLength:
        //     return QVariant(int(Qt::AlignRight | Qt::AlignVCenter));
        // case ColDirection:
        //     return QVariant(int(Qt::AlignHCenter | Qt::AlignVCenter));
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
    // 用 removeRows 而不是 reset：reset 会让 QHeaderView 把列宽恢复成默认值
    beginRemoveRows(QModelIndex(), 0, m_rows.size() - 1);
    m_rows.clear();
    m_rows.squeeze();
    endRemoveRows();
}

void TraceModel::appendFrames(const QVector<TraceFrame> &frames)
{
    if (frames.isEmpty())
        return;

    const int first = m_rows.size();
    beginInsertRows(QModelIndex(), first, first + frames.size() - 1);
    m_rows.append(frames);
    endInsertRows();

    trim();
    emit rowsAppended(first, frames.size());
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
