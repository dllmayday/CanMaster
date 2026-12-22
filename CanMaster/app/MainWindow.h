#ifndef CANMASTER_APP_MAINWINDOW_H
#define CANMASTER_APP_MAINWINDOW_H

#include <QMainWindow>

#include "UdsResponder.h"
#include "dbc/DbcDatabase.h"

class QComboBox;
class QLabel;
class QPlainTextEdit;
class QPushButton;

namespace ads {
class CDockManager;
class CDockWidget;
}

class CanTraceView;
class DbcDecodeView;
class DbcSendView;
class SendView;

/*!
 * \brief 主窗口：ADS 可停靠布局 + 全局工具条 + 视图间协调
 *
 * 各视图只关心自己的显示与操作；总线连接、DBC 加载、UDS 配置这类
 * 全局状态由 MainWindow 统一持有并下发，避免视图之间互相引用。
 */
class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;

private:
    void buildToolBar();
    void buildDocks();
    void buildMenus();
    /// 按需显示的视图在勾选时并入中央区域形成页签
    void dockIntoCenterOnDemand(ads::CDockWidget *dock);

    void toggleConnection();
    void loadDbc();
    void openUdsConfig();
    void appendLog(const QString &text);
    void updateConnectionUi(bool open, const QString &name);

    ads::CDockManager *m_dockManager = nullptr;
    ads::CDockWidget *m_canDock = nullptr;
    ads::CDockWidget *m_dbcDock = nullptr;
    ads::CDockWidget *m_sendDock = nullptr;
    ads::CDockWidget *m_dbcSendDock = nullptr;
    ads::CDockWidget *m_logDock = nullptr;

    as::dbc::DbcDatabase m_dbc;
    UdsConfig m_udsConfig;

    CanTraceView *m_canView = nullptr;
    DbcDecodeView *m_dbcView = nullptr;
    SendView *m_sendView = nullptr;
    DbcSendView *m_dbcSendView = nullptr;

    QComboBox *m_busCombo = nullptr;
    QPushButton *m_connectBtn = nullptr;
    QLabel *m_statusLabel = nullptr;
    QPlainTextEdit *m_logView = nullptr;
};

#endif // CANMASTER_APP_MAINWINDOW_H
