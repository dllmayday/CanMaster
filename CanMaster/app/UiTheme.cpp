#include "UiTheme.h"

#include <QApplication>
#include <QColor>
#include <QDir>
#include <QFont>
#include <QImage>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QPolygonF>
#include <QStandardPaths>
#include <QStyleFactory>

namespace {

/*!
 * 生成上下箭头 PNG（QSS 无法绘制三角形）
 *
 * 写到临时目录而不是资源文件：只需一次生成，非只读安装目录也能用；
 * 文件名按状态区分，QSS 里用占位符替换成绝对路径。
 */
QString makeArrowPng(const QString &dir, const QString &fileName, bool up, bool enabled)
{
    const int w = 18;
    const int h = 10;
    QImage image(w, h, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(enabled ? QColor(0x5A, 0x6B, 0x7F) : QColor(0xB6, 0xC0, 0xCC));

    QPolygonF triangle;
    if (up)
        triangle << QPointF(5, 7) << QPointF(13, 7) << QPointF(9, 3);
    else
        triangle << QPointF(5, 3) << QPointF(13, 3) << QPointF(9, 7);
    painter.drawPolygon(triangle);
    painter.end();

    const QString path = dir + QLatin1Char('/') + fileName;
    image.save(path, "PNG");
    return path;
}

/*! 生成勾选用的白色对号 PNG */
QString makeCheckPng(const QString &dir, const QString &fileName)
{
    const int size = 14;
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QPen pen(QColor(0xFF, 0xFF, 0xFF));
    pen.setWidthF(2.0);
    pen.setCapStyle(Qt::RoundCap);
    pen.setJoinStyle(Qt::RoundJoin);
    painter.setPen(pen);
    painter.drawPolyline(QPolygonF()
                         << QPointF(3.2, 7.4)
                         << QPointF(6.0, 10.2)
                         << QPointF(10.9, 4.2));
    painter.end();

    const QString path = dir + QLatin1Char('/') + fileName;
    image.save(path, "PNG");
    return path;
}

/*! 生成单选按钮选中用的白色圆点 PNG */
QString makeRadioDotPng(const QString &dir, const QString &fileName)
{
    const int size = 14;
    QImage image(size, size, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(0xFF, 0xFF, 0xFF));
    painter.drawEllipse(QPointF(7.0, 7.0), 2.8, 2.8);
    painter.end();

    const QString path = dir + QLatin1Char('/') + fileName;
    image.save(path, "PNG");
    return path;
}

const char *kStyleSheet = R"QSS(
/* ── 基础 ────────────────────────────────────────────── */
QWidget {
    color: #1F2937;
    font-size: 12px;
}
QMainWindow, QDialog {
    background: #F4F6F9;
}
QMainWindow::separator {
    background: #DCE3EC;
    width: 3px;
    height: 3px;
}

/* ── 菜单 ────────────────────────────────────────────── */
QMenuBar {
    background: #FFFFFF;
    border-bottom: 1px solid #DCE3EC;
    padding: 2px 6px;
}
QMenuBar::item {
    padding: 5px 10px;
    border-radius: 4px;
    background: transparent;
}
QMenuBar::item:selected {
    background: #E7EFFA;
    color: #0B4C8C;
}
QMenu {
    background: #FFFFFF;
    border: 1px solid #DCE3EC;
    padding: 4px;
}
QMenu::item {
    padding: 6px 26px 6px 20px;
    border-radius: 4px;
}
QMenu::item:selected {
    background: #E7EFFA;
    color: #0B4C8C;
}
QMenu::separator {
    height: 1px;
    background: #E5EAF1;
    margin: 4px 8px;
}

/* ── 工具条 ──────────────────────────────────────────── */
QToolBar {
    background: #FFFFFF;
    border: none;
    border-bottom: 1px solid #DCE3EC;
    spacing: 6px;
    padding: 4px 8px;
}
QToolBar::separator {
    width: 1px;
    background: #E1E7EF;
    margin: 6px 8px;
}
QToolBar QLabel {
    color: #5A6B7F;
}
QToolButton {
    padding: 4px 10px;
    border: 1px solid transparent;
    border-radius: 4px;
    background: transparent;
}
QToolButton:hover {
    background: #EDF3FB;
    border-color: #C9D3E0;
}
QToolButton:pressed {
    background: #E3EEFB;
}

/* ── 按钮 ────────────────────────────────────────────── */
QPushButton {
    background: #FFFFFF;
    border: 1px solid #C9D3E0;
    border-radius: 4px;
    padding: 4px 14px;
    min-height: 20px;
    color: #1F2937;
}
QPushButton:hover {
    background: #F2F7FE;
    border-color: #9DBBE0;
}
QPushButton:pressed {
    background: #E3EEFB;
}
QPushButton:disabled {
    color: #9AA6B5;
    background: #F6F8FB;
    border-color: #E0E6EE;
}
QPushButton[accent="true"] {
    background: #0B6BCB;
    border-color: #0B6BCB;
    color: #FFFFFF;
    font-weight: 600;
}
QPushButton[accent="true"]:hover {
    background: #0F7BE0;
    border-color: #0F7BE0;
}
QPushButton[accent="true"]:pressed {
    background: #0957A6;
    border-color: #0957A6;
}
QPushButton[accent="true"]:disabled {
    background: #A9C6E8;
    border-color: #A9C6E8;
    color: #F2F7FE;
}

/* ── 输入控件 ────────────────────────────────────────── */
QLineEdit, QComboBox, QSpinBox, QDoubleSpinBox {
    background: #FFFFFF;
    border: 1px solid #C9D3E0;
    border-radius: 4px;
    padding: 3px 8px;
    min-height: 20px;
    selection-background-color: #0B6BCB;
    selection-color: #FFFFFF;
}
QLineEdit:hover, QComboBox:hover, QSpinBox:hover, QDoubleSpinBox:hover {
    border-color: #9DBBE0;
}
QLineEdit:focus, QComboBox:focus, QSpinBox:focus, QDoubleSpinBox:focus {
    border-color: #0B6BCB;
}
QLineEdit:disabled, QComboBox:disabled, QSpinBox:disabled {
    background: #F6F8FB;
    color: #9AA6B5;
    border-color: #E0E6EE;
}
QComboBox::drop-down {
    border: none;
    width: 18px;
}
/* 数值框：QSS 给 QSpinBox 设了 border/padding 后基础样式不再画箭头，
   这里给出按钮几何并用运行时生成的小图片绘制箭头 */
QSpinBox, QDoubleSpinBox {
    padding-right: 20px;
}
QSpinBox::up-button, QDoubleSpinBox::up-button {
    subcontrol-origin: border;
    subcontrol-position: top right;
    width: 18px;
    border: none;
    border-left: 1px solid #C9D3E0;
    border-top-right-radius: 3px;
    background: #F2F6FB;
}
QSpinBox::down-button, QDoubleSpinBox::down-button {
    subcontrol-origin: border;
    subcontrol-position: bottom right;
    width: 18px;
    border: none;
    border-left: 1px solid #C9D3E0;
    border-bottom-right-radius: 3px;
    background: #F2F6FB;
}
QSpinBox::up-button:hover, QDoubleSpinBox::up-button:hover,
QSpinBox::down-button:hover, QDoubleSpinBox::down-button:hover {
    background: #E3EEFB;
}
QSpinBox::up-button:pressed, QDoubleSpinBox::up-button:pressed,
QSpinBox::down-button:pressed, QDoubleSpinBox::down-button:pressed {
    background: #CFE2F8;
}
QSpinBox::up-arrow, QDoubleSpinBox::up-arrow {
    image: url("%ARROW_UP%");
}
QSpinBox::down-arrow, QDoubleSpinBox::down-arrow {
    image: url("%ARROW_DOWN%");
}
QSpinBox::up-arrow:disabled, QDoubleSpinBox::up-arrow:disabled {
    image: url("%ARROW_UP_DISABLED%");
}
QSpinBox::down-arrow:disabled, QDoubleSpinBox::down-arrow:disabled {
    image: url("%ARROW_DOWN_DISABLED%");
}
QComboBox QAbstractItemView {
    background: #FFFFFF;
    border: 1px solid #DCE3EC;
    outline: 0;
    selection-background-color: #E7EFFA;
    selection-color: #0B4C8C;
}
QCheckBox, QRadioButton {
    spacing: 6px;
    color: #33465C;
}
QCheckBox::indicator, QRadioButton::indicator {
    width: 14px;
    height: 14px;
    border: 1px solid #C9D3E0;
    border-radius: 3px;
    background: #FFFFFF;
}
QRadioButton::indicator {
    border-radius: 7px;
}
QCheckBox::indicator:hover, QRadioButton::indicator:hover {
    border-color: #0B6BCB;
}
QCheckBox::indicator:checked {
    background: #0B6BCB;
    border-color: #0B6BCB;
    image: url("%CHECK_WHITE%");
}
QCheckBox::indicator:checked:disabled {
    background: #A9C6E8;
    border-color: #A9C6E8;
}
QRadioButton::indicator:checked {
    background: #0B6BCB;
    border-color: #0B6BCB;
    image: url("%RADIO_DOT_WHITE%");
}

/* ── 分组框 ──────────────────────────────────────────── */
QGroupBox {
    background: #FFFFFF;
    border: 1px solid #DCE3EC;
    border-radius: 6px;
    margin-top: 12px;
    padding: 10px 8px 8px 8px;
    font-weight: 600;
}
QGroupBox::title {
    subcontrol-origin: margin;
    subcontrol-position: top left;
    left: 10px;
    padding: 0 4px;
    color: #33465C;
}

/* ── 表格 ────────────────────────────────────────────── */
QTableView, QTableWidget, QTreeView, QListView {
    background: #FFFFFF;
    alternate-background-color: #F7FAFD;
    border: 1px solid #DCE3EC;
    border-radius: 6px;
    gridline-color: #E8EEF5;
    selection-background-color: #DCEBFA;
    selection-color: #0B3D75;
    outline: 0;
}
QTableView::item, QTableWidget::item {
    padding: 2px 6px;
    border-bottom: 1px solid #F0F4F9;
}
QTableView::item:selected, QTableWidget::item:selected {
    background: #DCEBFA;
    color: #0B3D75;
}
QHeaderView {
    background: #EDF1F7;
}
QHeaderView::section {
    background: #EDF1F7;
    color: #33465C;
    padding: 4px 8px;
    border: none;
    border-right: 1px solid #E3E9F1;
    border-bottom: 1px solid #DCE3EC;
    font-weight: 600;
}
QHeaderView::section:hover {
    background: #E3EAF3;
}
QTableCornerButton::section {
    background: #EDF1F7;
    border: none;
}

/* ── 文本区 / 日志 ───────────────────────────────────── */
QPlainTextEdit, QTextEdit {
    background: #FFFFFF;
    border: 1px solid #DCE3EC;
    border-radius: 6px;
    padding: 2px;
    selection-background-color: #0B6BCB;
    selection-color: #FFFFFF;
}
QPlainTextEdit#logView {
    font-family: "Cascadia Mono", "Consolas", "Courier New", monospace;
    font-size: 12px;
}

/* ── 分割条 ──────────────────────────────────────────── */
QSplitter::handle {
    background: #E8EEF5;
}
QSplitter::handle:horizontal {
    width: 3px;
}
QSplitter::handle:vertical {
    height: 3px;
}
QSplitter::handle:hover {
    background: #C3CEDA;
}

/* ── 滚动条 ──────────────────────────────────────────── */
QScrollBar:vertical {
    background: transparent;
    width: 10px;
    margin: 0;
}
QScrollBar::handle:vertical {
    background: #C3CEDA;
    border-radius: 5px;
    min-height: 24px;
}
QScrollBar::handle:vertical:hover {
    background: #A9B8C9;
}
QScrollBar:horizontal {
    background: transparent;
    height: 10px;
    margin: 0;
}
QScrollBar::handle:horizontal {
    background: #C3CEDA;
    border-radius: 5px;
    min-width: 24px;
}
QScrollBar::handle:horizontal:hover {
    background: #A9B8C9;
}
QScrollBar::add-line, QScrollBar::sub-line {
    width: 0;
    height: 0;
}
QScrollBar::add-page, QScrollBar::sub-page {
    background: transparent;
}

/* ── 状态栏 ──────────────────────────────────────────── */
QStatusBar {
    background: #FFFFFF;
    border-top: 1px solid #DCE3EC;
    color: #5A6B7F;
}
QStatusBar::item {
    border: none;
}
QLabel#statusChip {
    border-radius: 9px;
    padding: 2px 10px;
    background: #EEF1F5;
    color: #5A6B7F;
}
QLabel#statusChip[online="true"] {
    background: #E3F4E7;
    color: #1E6B33;
}

/* ── 停靠窗口（ADS）────────────────────────────────── */
ads--CDockContainerWidget {
    background: #F4F6F9;
}
ads--CDockAreaWidget {
    background: #F4F6F9;
}
ads--CDockWidget {
    background: #F4F6F9;
    border: 1px solid #DCE3EC;
    border-radius: 6px;
}
ads--CDockAreaTitleBar {
    background: #EDF1F7;
    border-bottom: 1px solid #DCE3EC;
    padding: 0;
}
ads--CDockWidgetTab {
    background: transparent;
    border: none;
    border-right: 1px solid #DCE3EC;
    padding: 6px 14px;
}
ads--CDockWidgetTab:hover {
    background: #E3EAF3;
}
ads--CDockWidgetTab[activeTab="true"] {
    background: #FFFFFF;
    border-top: 2px solid #0B6BCB;
}
ads--CDockWidgetTab QLabel {
    color: #5A6B7F;
}
ads--CDockWidgetTab[activeTab="true"] QLabel {
    color: #0B4C8C;
    font-weight: 600;
}
ads--CDockAreaTitleBar QToolButton {
    border: none;
    border-radius: 3px;
    padding: 2px;
}
ads--CDockAreaTitleBar QToolButton:hover {
    background: #D8E2EF;
}

/* ── 提示框 ──────────────────────────────────────────── */
QToolTip {
    background: #33465C;
    color: #FFFFFF;
    border: none;
    padding: 4px 8px;
    border-radius: 4px;
}
)QSS";

} // namespace

namespace UiTheme {

void apply(QApplication &app)
{
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));

    QPalette palette;
    palette.setColor(QPalette::Window, QColor(0xF4, 0xF6, 0xF9));
    palette.setColor(QPalette::WindowText, QColor(0x1F, 0x29, 0x37));
    palette.setColor(QPalette::Base, QColor(0xFF, 0xFF, 0xFF));
    palette.setColor(QPalette::AlternateBase, QColor(0xF7, 0xFA, 0xFD));
    palette.setColor(QPalette::Text, QColor(0x1F, 0x29, 0x37));
    palette.setColor(QPalette::Button, QColor(0xFF, 0xFF, 0xFF));
    palette.setColor(QPalette::ButtonText, QColor(0x1F, 0x29, 0x37));
    palette.setColor(QPalette::Highlight, QColor(0x0B, 0x6B, 0xCB));
    palette.setColor(QPalette::HighlightedText, QColor(0xFF, 0xFF, 0xFF));
    palette.setColor(QPalette::ToolTipBase, QColor(0x33, 0x46, 0x5C));
    palette.setColor(QPalette::ToolTipText, QColor(0xFF, 0xFF, 0xFF));
    palette.setColor(QPalette::PlaceholderText, QColor(0x9A, 0xA6, 0xB5));
    palette.setColor(QPalette::Disabled, QPalette::Text, QColor(0x9A, 0xA6, 0xB5));
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(0x9A, 0xA6, 0xB5));
    app.setPalette(palette);

    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setStyleHint(QFont::SansSerif);
    font.setPointSize(9);
    app.setFont(font);

    // 数值框上下箭头图片（QSS 不支持画三角形，只能用图片）
    const QString iconDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation)
                            + QStringLiteral("/canmaster-ui");
    QDir().mkpath(iconDir);

    QString styleSheet = QString::fromUtf8(kStyleSheet);
    styleSheet.replace(QStringLiteral("%ARROW_UP%"),
                       makeArrowPng(iconDir, QStringLiteral("spin-up.png"), true, true));
    styleSheet.replace(QStringLiteral("%ARROW_DOWN%"),
                       makeArrowPng(iconDir, QStringLiteral("spin-down.png"), false, true));
    styleSheet.replace(QStringLiteral("%ARROW_UP_DISABLED%"),
                       makeArrowPng(iconDir, QStringLiteral("spin-up-disabled.png"), true, false));
    styleSheet.replace(QStringLiteral("%ARROW_DOWN_DISABLED%"),
                       makeArrowPng(iconDir, QStringLiteral("spin-down-disabled.png"), false, false));
    styleSheet.replace(QStringLiteral("%CHECK_WHITE%"),
                       makeCheckPng(iconDir, QStringLiteral("check-white.png")));
    styleSheet.replace(QStringLiteral("%RADIO_DOT_WHITE%"),
                       makeRadioDotPng(iconDir, QStringLiteral("radio-dot-white.png")));

    app.setStyleSheet(styleSheet);
}

} // namespace UiTheme
