#ifndef CANMASTER_VIEWS_CANTRACEVIEW_H
#define CANMASTER_VIEWS_CANTRACEVIEW_H

#include <QVector>
#include <QWidget>

#include "app/Co.h"
#include "model/TraceFrame.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableView;
class TraceFilterProxy;
class TraceModel;

/*!
 * \brief CAN 轨迹视图：Rx / Tx 平铺显示，支持暂停、清空、列过滤、自动滚动
 *
 * 刷新走协程：BusSession 送来的一批帧先进入待处理队列，
 * flushLoop() 每 30ms 取最多 200 行入表并回到事件循环，
 * 因此高负载下拖动停靠窗口、点击过滤仍能即时响应。
 */
class CanTraceView : public QWidget
{
    Q_OBJECT

public:
    explicit CanTraceView(QWidget *parent = nullptr);
    ~CanTraceView() override;

    void setChannelName(const QString &name);

signals:
    void logMessage(const QString &text);

private:
    void buildUi();
    void applyFilters();
    void togglePaused();
    void clearAll();
    void applyDefaultColumnWidths();

    void onFramesLogged(const QVector<TraceFrame> &frames);
    co::Task flushLoop();

    TraceModel *m_model = nullptr;
    TraceFilterProxy *m_proxy = nullptr;
    QTableView *m_table = nullptr;

    QPushButton *m_pauseBtn = nullptr;
    QPushButton *m_clearBtn = nullptr;
    QCheckBox *m_autoScroll = nullptr;
    QSpinBox *m_limitSpin = nullptr;
    QLabel *m_countLabel = nullptr;

    QComboBox *m_frameTypeFilter = nullptr;
    QComboBox *m_canTypeFilter = nullptr;
    QComboBox *m_dirFilter = nullptr;
    QLineEdit *m_idFilter = nullptr;
    QLineEdit *m_dataFilter = nullptr;

    QVector<TraceFrame> m_pending;
    bool m_paused = false;
    co::Task m_loop;
};

#endif // CANMASTER_VIEWS_CANTRACEVIEW_H
