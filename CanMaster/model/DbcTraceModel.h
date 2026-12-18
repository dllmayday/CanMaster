#ifndef CANMASTER_MODEL_DBCTRACEMODEL_H
#define CANMASTER_MODEL_DBCTRACEMODEL_H

#include <QAbstractTableModel>
#include <QHash>
#include <QVector>

#include "TraceFrame.h"
#include "dbc/DbcDatabase.h"

/// 聚合表的一行：同一 ID 的最新帧 + 计数 + 解码结果
/// （放在类外，moc 不支持 Q_OBJECT 类内的嵌套类型）
struct DbcTraceRow {
    TraceFrame frame;
    const as::dbc::Message *message = nullptr;
    quint64 count = 0;
    QVector<as::dbc::DecodedSignal> signalValues;   ///< 注意：不能叫 signals（Qt 宏）
};

/*!
 * \brief DBC 视图的上半表格：按 ID 聚合，同一 ID 的报文只占一行并实时刷新
 *
 * 与 TraceModel 的区别：这里是"当前值"视图而不是流水账。每次收到帧就更新
 * 对应行的数据 / 计数 / 周期，并重新解码出信号列表，供下方详情表展示。
 */
class DbcTraceModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column {
        ColSeq = 0,
        ColTime,
        ColName,
        ColId,
        ColFrameType,
        ColDirection,
        ColCount,
        ColLength,
        ColData,
        ColPeriodMs,
        ColumnCount
    };

    explicit DbcTraceModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

    /// 切换 DBC 数据库（会清空已有行）
    void setDatabase(const as::dbc::DbcDatabase *database);
    const as::dbc::DbcDatabase *database() const { return m_db; }

    void appendFrames(const QVector<TraceFrame> &frames);
    void clearFrames();

    const QVector<as::dbc::DecodedSignal> &signalsAt(int row) const;
    const as::dbc::Message *messageAt(int row) const;
    const TraceFrame *frameAt(int row) const;

signals:
    /// 某行内容被刷新（详情表据此更新）
    void rowUpdated(int row);

private:
    static quint32 frameKey(const TraceFrame &frame);

    QVector<DbcTraceRow> m_rows;
    QHash<quint32, int> m_index;
    const as::dbc::DbcDatabase *m_db = nullptr;
};

#endif // CANMASTER_MODEL_DBCTRACEMODEL_H
