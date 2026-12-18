#ifndef CANMASTER_MODEL_TRACEFILTERPROXY_H
#define CANMASTER_MODEL_TRACEFILTERPROXY_H

#include <QHash>
#include <QSortFilterProxyModel>
#include <QString>

/*!
 * \brief 按列过滤的代理模型（CAN 视图表头下方的过滤行使用）
 *
 * 每列两种匹配方式：
 *  - contains：文本包含（ID、数据等自由输入）；
 *  - exact   ：与下拉项相等，"全部"用空串表示不过滤。
 */
class TraceFilterProxy : public QSortFilterProxyModel
{
    Q_OBJECT

public:
    explicit TraceFilterProxy(QObject *parent = nullptr);

    void setColumnContains(int column, const QString &text);
    void setColumnExact(int column, const QString &text);
    void clearFilters();

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override;

private:
    QHash<int, QString> m_contains;
    QHash<int, QString> m_exact;
};

#endif // CANMASTER_MODEL_TRACEFILTERPROXY_H
