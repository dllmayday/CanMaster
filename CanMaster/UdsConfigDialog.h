#ifndef UDSCONFIGDIALOG_H
#define UDSCONFIGDIALOG_H

#include "UdsResponder.h"

#include <QDialog>

class QLineEdit;
class QComboBox;
class QTableWidget;

/*!
 * \brief 通用 UDS 响应配置界面
 *
 *  - UDS 请求 CAN ID / 响应 CAN ID / 帧格式（经典 CAN、CAN-FD）
 *  - 表格维护「请求报文(HEX) → 完整响应报文(HEX，含响应 SID)」
 *  - 「导入 Profile JSON」直接读取 virtual_profiles 目录下的 JSON 的 udsResponses
 *    （支持内联 data 与 dataFile），并按原虚拟通道语义展开为完整正响应
 */
class UdsConfigDialog : public QDialog
{
    Q_OBJECT
public:
    explicit UdsConfigDialog(const UdsConfig &current, QWidget *parent = nullptr);

    UdsConfig config() const;

public slots:
    void accept() override;

private slots:
    void addRow();
    void removeSelectedRows();
    void clearRows();
    void importProfileJson();

private:
    bool buildConfig(UdsConfig &out, QString *error) const;
    void appendRow(const QByteArray &request, const QByteArray &response);
    bool appendOrUpdateRow(const QByteArray &request, const QByteArray &response);

    QLineEdit *m_reqIdEdit = nullptr;
    QLineEdit *m_resIdEdit = nullptr;
    QComboBox *m_frameModeCombo = nullptr;
    QTableWidget *m_table = nullptr;
};

#endif // UDSCONFIGDIALOG_H
