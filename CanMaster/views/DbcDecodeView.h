#ifndef CANMASTER_VIEWS_DBCDECODEVIEW_H
#define CANMASTER_VIEWS_DBCDECODEVIEW_H

#include <QVector>
#include <QWidget>

#include "app/Co.h"
#include "model/TraceFrame.h"

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableView;
class QTableWidget;
class DbcTraceModel;
class TraceFilterProxy;

namespace as::dbc {
class DbcDatabase;
}

/*!
 * \brief DBC 解析视图：上半按 ID 聚合显示，下半显示选中报文的信号解析结果
 *
 * 刷新同样走协程：报文入表与信号详情刷新都在 uiLoop() 内按 30ms / 60ms
 * 节流，避免同一 ID 高频报文把详情表刷爆。
 */
class DbcDecodeView : public QWidget
{
    Q_OBJECT

public:
    explicit DbcDecodeView(QWidget *parent = nullptr);
    ~DbcDecodeView() override;

    void setDatabase(const as::dbc::DbcDatabase *database);

signals:
    void requestLoadDbc();
    void logMessage(const QString &text);

private:
    void buildUi();
    void applyFilters();
    void togglePaused();
    void clearAll();
    void rebuildDetail();
    void applyDefaultColumnWidths();

    void onFramesLogged(const QVector<TraceFrame> &frames);
    co::Task uiLoop();

    DbcTraceModel *m_model = nullptr;
    TraceFilterProxy *m_proxy = nullptr;
    QTableView *m_table = nullptr;
    QTableWidget *m_detail = nullptr;

    QPushButton *m_pauseBtn = nullptr;
    QPushButton *m_clearBtn = nullptr;
    QLineEdit *m_filterEdit = nullptr;
    QLabel *m_fileLabel = nullptr;
    QLabel *m_countLabel = nullptr;

    QVector<TraceFrame> m_pending;
    bool m_paused = false;
    bool m_detailDirty = false;
    qint64 m_lastDetailRefresh = 0;
    co::Task m_loop;
};

#endif // CANMASTER_VIEWS_DBCDECODEVIEW_H
