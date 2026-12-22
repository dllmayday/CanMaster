#ifndef CANMASTER_APP_UITHEME_H
#define CANMASTER_APP_UITHEME_H

class QApplication;

/*!
 * \brief 全局浅色工业风样式
 *
 * 统一设置 Fusion 风格、调色板、字体与 QSS：
 *  - 白底面板 + 浅灰工作区，蓝色作为强调色（主操作按钮、选中行、焦点边框）；
 *  - 表格使用斑马纹、浅色表头、行内细分隔线，长时间看报文更省眼；
 *  - 停靠窗口（ADS）页签与标题栏单独配色，激活页签带顶部强调线。
 */
namespace UiTheme {
void apply(QApplication &app);
}

#endif // CANMASTER_APP_UITHEME_H
