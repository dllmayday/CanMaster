#include "MainWindow.h"

#include <QAction>
#include <QComboBox>
#include <QDateTime>
#include <QFileDialog>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSize>
#include <QStatusBar>
#include <QStyle>
#include <QToolBar>

#include "DockAreaWidget.h"
#include "DockManager.h"
#include "DockWidget.h"

#include "BusSession.h"
#include "UdsConfigDialog.h"
#include "views/CanTraceView.h"
#include "views/DbcDecodeView.h"
#include "views/DbcSendView.h"
#include "views/SendView.h"

MainWindow::MainWindow(QWidget *parent) : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("CanMaster - 虚拟 CAN 总线分析工具"));
    resize(1440, 900);

    ads::CDockManager::setConfigFlag(ads::CDockManager::OpaqueSplitterResize, true);
    ads::CDockManager::setConfigFlag(ads::CDockManager::FocusHighlighting, true);
    ads::CDockManager::setConfigFlag(ads::CDockManager::XmlCompressionEnabled, false);

    m_dockManager = new ads::CDockManager(this);
    setCentralWidget(m_dockManager);

    buildToolBar();
    buildDocks();
    buildMenus();

    statusBar()->showMessage(QStringLiteral("就绪"));

    connect(&BusSession::instance(), &BusSession::framesLogged, this,
            [this](const QVector<TraceFrame> &, const QStringList &messages) {
                for (const QString &text : messages)
                    appendLog(text);
            });
    connect(&BusSession::instance(), &BusSession::connectionChanged, this,
            &MainWindow::updateConnectionUi);
}

MainWindow::~MainWindow()
{
    // 解析线程捕获了 this 用于回投结果，必须等它结束后再拆窗口；
    // 回投用 QueuedConnection，队列里残留的调用会随 QObject 析构被丢弃
    if (m_dbcThread.joinable())
        m_dbcThread.join();
    BusSession::instance().close();
}

void MainWindow::buildToolBar()
{
    QToolBar *bar = addToolBar(QStringLiteral("主工具条"));
    bar->setMovable(false);
    bar->setIconSize(QSize(18, 18));

    bar->addWidget(new QLabel(QStringLiteral("  总线: "), this));
    m_busCombo = new QComboBox(this);
    m_busCombo->setEditable(true);
    m_busCombo->addItem(QStringLiteral("Default"));
    m_busCombo->setMinimumWidth(140);
    bar->addWidget(m_busCombo);

    m_connectBtn = new QPushButton(QStringLiteral("连接总线"), this);
    m_connectBtn->setProperty("accent", true);   // 主操作用强调色
    bar->addWidget(m_connectBtn);
    bar->addSeparator();

    QAction *dbcAction = bar->addAction(QStringLiteral("导入 DBC"));
    connect(dbcAction, &QAction::triggered, this, &MainWindow::loadDbc);

    QAction *udsAction = bar->addAction(QStringLiteral("UDS 响应配置"));
    connect(udsAction, &QAction::triggered, this, &MainWindow::openUdsConfig);

    bar->addSeparator();
    m_statusLabel = new QLabel(QStringLiteral("未连接"), this);
    m_statusLabel->setObjectName(QStringLiteral("statusChip"));
    m_statusLabel->setProperty("online", false);
    bar->addWidget(m_statusLabel);

    connect(m_connectBtn, &QPushButton::clicked, this, &MainWindow::toggleConnection);
}

void MainWindow::buildDocks()
{
    m_canView = new CanTraceView(this);
    m_dbcView = new DbcDecodeView(this);
    m_sendView = new SendView(this);
    m_dbcSendView = new DbcSendView(this);

    connect(m_dbcView, &DbcDecodeView::requestLoadDbc, this, &MainWindow::loadDbc);
    connect(m_dbcSendView, &DbcSendView::requestLoadDbc, this, &MainWindow::loadDbc);
    connect(m_dbcView, &DbcDecodeView::logMessage, this, &MainWindow::appendLog);
    connect(m_sendView, &SendView::logMessage, this, &MainWindow::appendLog);
    connect(m_dbcSendView, &DbcSendView::logMessage, this, &MainWindow::appendLog);

    // 默认只显示：中央 CAN 轨迹视图 + 下方日志视图
    m_canDock = new ads::CDockWidget(m_dockManager, QStringLiteral("CAN 视图"));
    m_canDock->setWidget(m_canView);
    m_dockManager->addDockWidget(ads::CenterDockWidgetArea, m_canDock);

    m_logView = new QPlainTextEdit(this);
    m_logView->setObjectName(QStringLiteral("logView"));
    m_logView->setReadOnly(true);
    m_logView->setMaximumBlockCount(5000);
    m_logDock = new ads::CDockWidget(m_dockManager, QStringLiteral("日志"));
    m_logDock->setWidget(m_logView);
    m_dockManager->addDockWidget(ads::BottomDockWidgetArea, m_logDock);

    // 其余视图先不加入布局：从"视图"菜单勾选后，作为页签并入中央区域
    m_dbcDock = new ads::CDockWidget(m_dockManager, QStringLiteral("DBC 视图"));
    m_dbcDock->setWidget(m_dbcView);

    m_sendDock = new ads::CDockWidget(m_dockManager, QStringLiteral("发送数据"));
    m_sendDock->setWidget(m_sendView);

    m_dbcSendDock = new ads::CDockWidget(m_dockManager, QStringLiteral("DBC 发送"));
    m_dbcSendDock->setWidget(m_dbcSendView);

    for (ads::CDockWidget *dock : { m_dbcDock, m_sendDock, m_dbcSendDock })
        dockIntoCenterOnDemand(dock);
}

/*!
 * 让"按需显示"的视图统一并入中央区域形成页签
 *
 * 这些视图创建时没有 addDockWidget，toggleViewAction 无法自行显示它们，
 * 因此在勾选（triggered(true)）时把它挂到 CAN 视图所在的区域；
 * 之后取消勾选/再次勾选就由 ADS 自己管理显示与隐藏。
 */
void MainWindow::dockIntoCenterOnDemand(ads::CDockWidget *dock)
{
    QAction *action = dock->toggleViewAction();
    connect(action, &QAction::triggered, this, [this, dock](bool checked) {
        if (!checked || dock->dockAreaWidget() != nullptr)
            return;
        ads::CDockAreaWidget *canArea = m_canDock ? m_canDock->dockAreaWidget() : nullptr;
        m_dockManager->addDockWidget(ads::CenterDockWidgetArea, dock, canArea);
        dock->toggleView(true);
    });
}

void MainWindow::buildMenus()
{
    QMenu *fileMenu = menuBar()->addMenu(QStringLiteral("文件"));
    QAction *loadAction = fileMenu->addAction(QStringLiteral("导入 DBC..."));
    connect(loadAction, &QAction::triggered, this, &MainWindow::loadDbc);
    QAction *udsAction = fileMenu->addAction(QStringLiteral("UDS 响应配置..."));
    connect(udsAction, &QAction::triggered, this, &MainWindow::openUdsConfig);
    fileMenu->addSeparator();
    QAction *quitAction = fileMenu->addAction(QStringLiteral("退出"));
    connect(quitAction, &QAction::triggered, this, &QWidget::close);

    QMenu *viewMenu = menuBar()->addMenu(QStringLiteral("视图"));
    viewMenu->addAction(m_canDock->toggleViewAction());
    viewMenu->addAction(m_dbcDock->toggleViewAction());
    viewMenu->addAction(m_sendDock->toggleViewAction());
    viewMenu->addAction(m_dbcSendDock->toggleViewAction());
    viewMenu->addAction(m_logDock->toggleViewAction());
}

void MainWindow::toggleConnection()
{
    BusSession &session = BusSession::instance();

    if (session.isOpen()) {
        session.close();
        appendLog(QStringLiteral("总线已断开"));
        return;
    }

    BusSession::instance().setUdsConfig(m_udsConfig);
    QString error;
    const QString busName = m_busCombo->currentText().trimmed();
    if (!session.open(busName, &error)) {
        appendLog(QStringLiteral("连接虚拟总线失败：%1").arg(error));
        QMessageBox::warning(this, QStringLiteral("连接失败"), error);
        return;
    }

    appendLog(QStringLiteral("总线已连接：%1").arg(busName));
    if (m_udsConfig.entries.isEmpty())
        appendLog(QStringLiteral("UDS 应答尚未配置（工具条「UDS 响应配置」可添加或导入 Profile JSON）"));
    else
        appendLog(QStringLiteral("UDS 应答已就绪：请求 ID=0x%1，响应 ID=0x%2，条目=%3")
                      .arg(m_udsConfig.reqCanId, 0, 16)
                      .arg(m_udsConfig.resCanId, 0, 16)
                      .arg(m_udsConfig.entries.size()));
}

void MainWindow::loadDbc()
{
    if (m_dbcLoading) {
        appendLog(QStringLiteral("上一个 DBC 仍在解析中，请稍候…"));
        return;
    }

    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("导入 DBC"), QString(),
                                                      QStringLiteral("DBC (*.dbc)"));
    if (path.isEmpty())
        return;

    // 上一次解析已结束，回收线程句柄后再起新的（一次性任务，不复用线程）
    if (m_dbcThread.joinable())
        m_dbcThread.join();

    m_dbcLoading = true;
    statusBar()->showMessage(QStringLiteral("正在解析 DBC：%1 …").arg(path));
    appendLog(QStringLiteral("开始解析 DBC：%1").arg(path));

    // 工作线程里只碰自己的 DbcDatabase（纯 C++、无 QObject），
    // 解析完成后把整个库的所有权回投到 GUI 线程，期间旧库保持可用。
    auto result = std::make_shared<DbcLoadResult>();
    result->path = path;
    m_dbcThread = std::thread([this, result]() {
        auto db = std::make_unique<as::dbc::DbcDatabase>();
        if (db->loadFromFile(result->path))
            result->db = std::move(db);
        else
            result->error = db->lastError();

        QMetaObject::invokeMethod(this, [this, result]() { applyLoadedDbc(result); },
                                  Qt::QueuedConnection);
    });
}

/*!
 * 在 GUI 线程里接管解析结果
 *
 * 换库与 setDatabase() 之间不会回到事件循环，因此视图拿到新指针时
 * 旧指针虽已释放也不会被访问；解析失败则完全保留旧库。
 */
void MainWindow::applyLoadedDbc(const std::shared_ptr<DbcLoadResult> &result)
{
    m_dbcLoading = false;
    statusBar()->showMessage(QStringLiteral("就绪"));

    if (!result->db) {
        appendLog(QStringLiteral("DBC 解析失败：%1").arg(result->error));
        QMessageBox::critical(this, QStringLiteral("DBC 导入失败"), result->error);
        return;
    }

    m_dbc = std::move(result->db);
    m_dbcView->setDatabase(m_dbc.get());
    m_dbcSendView->setDatabase(m_dbc.get());
    appendLog(QStringLiteral("DBC 已导入：%1（%2 条报文，%3 个信号）")
                  .arg(result->path)
                  .arg(m_dbc->messages().size())
                  .arg(m_dbc->stats().signalCount));
}

void MainWindow::openUdsConfig()
{
    UdsConfigDialog dialog(m_udsConfig, this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    m_udsConfig = dialog.config();
    BusSession::instance().setUdsConfig(m_udsConfig);
    appendLog(QStringLiteral("UDS 响应配置已更新：请求 ID=0x%1，响应 ID=0x%2，条目=%3")
                  .arg(m_udsConfig.reqCanId, 0, 16)
                  .arg(m_udsConfig.resCanId, 0, 16)
                  .arg(m_udsConfig.entries.size()));
}

void MainWindow::appendLog(const QString &text)
{
    if (!m_logView || text.isEmpty())
        return;
    m_logView->appendPlainText(QDateTime::currentDateTime().toString(QStringLiteral("hh:mm:ss.zzz "))
                               + text);
}

void MainWindow::updateConnectionUi(bool open, const QString &name)
{
    m_connectBtn->setText(open ? QStringLiteral("断开总线") : QStringLiteral("连接总线"));
    m_statusLabel->setText(open ? QStringLiteral("已连接：%1").arg(name)
                                : QStringLiteral("未连接"));
    m_statusLabel->setProperty("online", open);
    m_statusLabel->style()->unpolish(m_statusLabel);
    m_statusLabel->style()->polish(m_statusLabel);
    m_busCombo->setEnabled(!open);
    if (open)
        m_busCombo->setItemText(m_busCombo->currentIndex(), name);
}
