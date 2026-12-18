#include "TraceFilterProxy.h"

TraceFilterProxy::TraceFilterProxy(QObject *parent) : QSortFilterProxyModel(parent)
{
    setDynamicSortFilter(true);
}

void TraceFilterProxy::setColumnContains(int column, const QString &text)
{
    const QString trimmed = text.trimmed();
    if (m_contains.value(column) == trimmed)
        return;
    if (trimmed.isEmpty())
        m_contains.remove(column);
    else
        m_contains.insert(column, trimmed);
    invalidateFilter();
}

void TraceFilterProxy::setColumnExact(int column, const QString &text)
{
    if (m_exact.value(column) == text)
        return;
    if (text.isEmpty())
        m_exact.remove(column);
    else
        m_exact.insert(column, text);
    invalidateFilter();
}

void TraceFilterProxy::clearFilters()
{
    if (m_contains.isEmpty() && m_exact.isEmpty())
        return;
    m_contains.clear();
    m_exact.clear();
    invalidateFilter();
}

bool TraceFilterProxy::filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const
{
    const QAbstractItemModel *model = sourceModel();
    if (!model)
        return true;

    for (auto it = m_exact.constBegin(); it != m_exact.constEnd(); ++it) {
        const QString value =
            model->index(sourceRow, it.key(), sourceParent).data(Qt::DisplayRole).toString();
        if (value != it.value())
            return false;
    }

    for (auto it = m_contains.constBegin(); it != m_contains.constEnd(); ++it) {
        const QString value =
            model->index(sourceRow, it.key(), sourceParent).data(Qt::DisplayRole).toString();
        if (!value.contains(it.value(), Qt::CaseInsensitive))
            return false;
    }
    return true;
}
