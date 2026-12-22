#include "DbcTraceModel.h"

#include <QBrush>
#include <QColor>
#include <QSet>
#include <QStringList>

quint32 DbcTraceModel::frameKey(const TraceFrame &frame)
{
    return frame.id | (frame.extended ? 0x80000000u : 0u);
}

DbcTraceModel::DbcTraceModel(QObject *parent) : QAbstractTableModel(parent) {}

int DbcTraceModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_rows.size();
}

int DbcTraceModel::columnCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

void DbcTraceModel::setDatabase(const as::dbc::DbcDatabase *database)
{
    beginResetModel();
    m_rows.clear();
    m_index.clear();
    m_db = database;
    endResetModel();
}

void DbcTraceModel::clearFrames()
{
    if (m_rows.isEmpty())
        return;
    beginResetModel();
    m_rows.clear();
    m_index.clear();
    endResetModel();
}

const QVector<as::dbc::DecodedSignal> &DbcTraceModel::signalsAt(int row) const
{
    static const QVector<as::dbc::DecodedSignal> empty;
    if (row < 0 || row >= m_rows.size())
        return empty;
    return m_rows.at(row).signalValues;
}

const as::dbc::Message *DbcTraceModel::messageAt(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return nullptr;
    return m_rows.at(row).message;
}

const TraceFrame *DbcTraceModel::frameAt(int row) const
{
    if (row < 0 || row >= m_rows.size())
        return nullptr;
    return &m_rows.at(row).frame;
}

void DbcTraceModel::appendFrames(const QVector<TraceFrame> &frames)
{
    if (frames.isEmpty())
        return;

    QSet<int> touched;
    QVector<DbcTraceRow> newRows;
    const int base = m_rows.size();

    for (const TraceFrame &frame : frames) {
        const quint32 key = frameKey(frame);

        const auto it = m_index.constFind(key);
        if (it != m_index.constEnd()) {
            // 同一批里可能出现同一个 ID 两次：第一次登记进 m_index 时行还在
            // newRows 里没进 m_rows，此时 index >= base，必须落到 newRows 上，
            // 否则 m_rows[index] 越界（Debug 版直接 assert）。
            const int index = it.value();
            DbcTraceRow *row = nullptr;
            if (index < base)
                row = &m_rows[index];
            else if (index - base < newRows.size())
                row = &newRows[index - base];
            if (!row)
                continue;

            if (row->frame.timestampUs > 0)
                row->frame.periodMs = double(frame.timestampUs - row->frame.timestampUs) / 1000.0;
            row->frame = frame;
            row->count += 1;
            if (m_db)
                row->signalValues = m_db->decode(frame.id, frame.extended,
                                                 reinterpret_cast<const quint8 *>(frame.data.constData()),
                                                 frame.length)
                                        .signalValues;
            touched.insert(index);
            continue;
        }

        DbcTraceRow row;
        row.frame = frame;
        row.count = 1;
        if (m_db) {
            row.message = m_db->messageById(frame.id, frame.extended);
            row.signalValues = m_db->decode(frame.id, frame.extended,
                                            reinterpret_cast<const quint8 *>(frame.data.constData()),
                                            frame.length)
                                   .signalValues;
        }
        m_index.insert(key, base + newRows.size());
        newRows.append(row);
    }

    if (!newRows.isEmpty()) {
        const int first = m_rows.size();
        beginInsertRows(QModelIndex(), first, first + newRows.size() - 1);
        m_rows.append(newRows);
        endInsertRows();
        for (int i = 0; i < newRows.size(); ++i)
            touched.insert(first + i);
    }

    for (int row : touched) {
        if (row < m_rows.size())
            emit dataChanged(index(row, 0), index(row, ColumnCount - 1));
    }
    for (int row : touched)
        emit rowUpdated(row);
}

QVariant DbcTraceModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() >= m_rows.size())
        return QVariant();

    const DbcTraceRow &row = m_rows.at(index.row());
    const TraceFrame &frame = row.frame;

    if (role == Qt::DisplayRole) {
        switch (index.column()) {
        case ColSeq:       return index.row();
        case ColTime:      return frame.timeText();
        case ColName:      return row.message ? row.message->name : QStringLiteral("（未定义）");
        case ColId:        return frame.idText();
        case ColFrameType: return frame.typeText();
        case ColDirection: return frame.dirText();
        case ColCount:     return row.count;
        case ColLength:    return frame.length;
        case ColData:      return frame.dataText();
        case ColPeriodMs:  return frame.periodText();
        default:           return QVariant();
        }
    }

    if (role == Qt::TextAlignmentRole) {
        switch (index.column()) {
        case ColSeq:
        case ColCount:
        case ColLength:
        case ColPeriodMs:
            return QVariant(int(Qt::AlignRight | Qt::AlignVCenter));
        case ColDirection:
            return QVariant(int(Qt::AlignHCenter | Qt::AlignVCenter));
        default:
            return QVariant();
        }
    }

    if (role == Qt::ForegroundRole && row.message == nullptr)
        return QBrush(QColor(0x9E, 0x9E, 0x9E));

    if (role == Qt::ToolTipRole) {
        if (index.column() == ColName && row.message && !row.message->comment.isEmpty())
            return row.message->comment;
        if (index.column() == ColData)
            return frame.dataText();
    }

    return QVariant();
}

QVariant DbcTraceModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return QVariant();
    switch (section) {
    case ColSeq:       return QStringLiteral("序号");
    case ColTime:      return QStringLiteral("时间");
    case ColName:      return QStringLiteral("报文名");
    case ColId:        return QStringLiteral("帧ID(Hex)");
    case ColFrameType: return QStringLiteral("帧类型");
    case ColDirection: return QStringLiteral("方向");
    case ColCount:     return QStringLiteral("计数");
    case ColLength:    return QStringLiteral("长度");
    case ColData:      return QStringLiteral("数据(Hex)");
    case ColPeriodMs:  return QStringLiteral("周期(ms)");
    default:           return QVariant();
    }
}
