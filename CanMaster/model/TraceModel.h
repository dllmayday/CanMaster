#ifndef CANMASTER_MODEL_TRACEMODEL_H
#define CANMASTER_MODEL_TRACEMODEL_H

#include <QAbstractTableModel>
#include <QHash>
#include <QVector>

#include "TraceFrame.h"

/*!
 * \brief CAN 视图的表格模型：按到达顺序平铺 Rx / Tx 报文
 *
 * 行数上限可配置（默认 20 万行），超出后按 10% 批量裁掉最旧数据，
 * 避免逐行 removeRow 带来的 O(n) 抖动。
 *
 * 派生的两列：
 *  - 响应时间：收到 Rx 时，与"最近一条尚未配对的 Tx"配对取时间差
 *    （请求/应答 ID 不同，因此不按 ID 匹配；5s 内才算有效）；
 *  - 周期：同 ID 同方向相邻两帧的时间差。
 */
class TraceModel : public QAbstractTableModel
{
    Q_OBJECT

public:
    enum Column {
        ColSeq = 0,
        ColTime,
        ColChannel,
        ColId,
        ColFrameType,
        ColCanType,
        ColDirection,
        ColLength,
        ColData,
        ColResponseMs,
        ColPeriodMs,
        ColumnCount
    };

    explicit TraceModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    int columnCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;

    /// 追加一批帧（由视图协程分批调用，单批建议 ≤ 500 行）
    void appendFrames(const QVector<TraceFrame> &frames);
    void clearFrames();

    int maxRows() const { return m_maxRows; }
    void setMaxRows(int rows);

    const TraceFrame &frameAt(int row) const { return m_rows.at(row); }
    qint64 lastTimestampUs() const { return m_lastTimestampUs; }

signals:
    void rowsAppended(int firstRow, int count);

private:
    void trim();

    QVector<TraceFrame> m_rows;
    QHash<quint32, qint64> m_lastSeenUs;   ///< key = id | (扩展帧 ? 0x80000000 : 0)
    QVector<qint64> m_pendingTxUs;         ///< 尚未被 Rx 配对的 Tx 时刻
    int m_maxRows = 200000;
    qint64 m_lastTimestampUs = 0;
};

#endif // CANMASTER_MODEL_TRACEMODEL_H
