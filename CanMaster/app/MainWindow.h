#ifndef CANMASTER_APP_MAINWINDOW_H
#define CANMASTER_APP_MAINWINDOW_H

#include <QMainWindow>

#include <memory>
#include <thread>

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
    /// 后台解析 DBC 的结果：解析成功时 db 非空，失败时只有 error 有效
    struct DbcLoadResult {
        std::unique_ptr<as::dbc::DbcDatabase> db;
        QString error;
        QString path;
    };

    void buildToolBar();
    void buildDocks();
    void buildMenus();
    /// 按需显示的视图在勾选时并入中央区域形成页签
    void dockIntoCenterOnDemand(ads::CDockWidget *dock);

    void toggleConnection();
    /*!
     * \brief 选择 DBC 文件并在工作线程里解析，解析完成后回投到 GUI 线程换库
     *
     * 大文件（几 MB、上万信号）解析需要秒级时间，同步解析会冻住整个窗口，
     * 因此这里只做"选文件 + 起线程"，结果统一由 applyLoadedDbc() 落地。
     */
    void loadDbc();
    /// 在 GUI 线程里接管解析结果：成功换库并下发给视图，失败保留旧库
    void applyLoadedDbc(const std::shared_ptr<DbcLoadResult> &result);
    void openUdsConfig();
    void appendLog(const QString &text);
    void updateConnectionUi(bool open, const QString &name);

    ads::CDockManager *m_dockManager = nullptr;
    ads::CDockWidget *m_canDock = nullptr;
    ads::CDockWidget *m_dbcDock = nullptr;
    ads::CDockWidget *m_sendDock = nullptr;
    ads::CDockWidget *m_dbcSendDock = nullptr;
    ads::CDockWidget *m_logDock = nullptr;

    /// 当前生效的 DBC：指针形式，解析线程拿到新库后整体替换
    /// （DbcDatabase 不可拷贝/移动，只能在"换指针"这一层做原子切换）
    std::unique_ptr<as::dbc::DbcDatabase> m_dbc;
    /// DBC 解析工作线程：一次性任务，每次导入新建，下次导入前 join 回收
    std::thread m_dbcThread;
    bool m_dbcLoading = false;   ///< 解析进行中，用于阻止重复触发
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
