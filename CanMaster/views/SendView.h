#ifndef CANMASTER_VIEWS_SENDVIEW_H
#define CANMASTER_VIEWS_SENDVIEW_H

#include <QWidget>

#include "app/BusSession.h"
#include "app/Co.h"

class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

/*!
 * \brief 普通发送视图：单帧发送区 + 列表发送区
 *
 * 参照主流上位机的"帧发送 / 列表发送"布局：
 *  - 上方按 通道 / 帧类型 / CAN类型 / 帧格式 / ID / 数据 / 次数 / 间隔 组帧，
 *    可立即发送（按次数与间隔循环）或加入下方列表；
 *  - 下方列表可勾选、排序、增删、导入导出，并用协程按间隔循环发送。
 */
class SendView : public QWidget
{
    Q_OBJECT

public:
    explicit SendView(QWidget *parent = nullptr);
    ~SendView() override;

signals:
    void logMessage(const QString &text);

private:
    void buildUi();

    void addFormToModel();
    void removeSelectedRows();
    void moveSelectedRow(int delta);
    void selectAllRows(bool selected);
    void clearRows();
    void importRows();
    void exportRows();

    void startImmediateSend();
    void startListSend();
    void stopSending();

    bool buildRequestFromForm(CanSendRequest *request, QString *error) const;
    bool buildRequestFromRow(int row, CanSendRequest *request, QString *error) const;
    void setRowStatus(int row, const QString &status);
    void refreshRowNumbers();
    bool sendOnce(const CanSendRequest &request);

    co::Task immediateLoop(int repeat, int intervalMs);
    co::Task listLoop();

    QComboBox *m_channelCombo = nullptr;
    QComboBox *m_frameTypeCombo = nullptr;
    QComboBox *m_canTypeCombo = nullptr;
    QComboBox *m_frameFormatCombo = nullptr;
    QLineEdit *m_idEdit = nullptr;
    QSpinBox *m_dlcSpin = nullptr;
    QLineEdit *m_dataEdit = nullptr;
    QSpinBox *m_repeatSpin = nullptr;
    QSpinBox *m_intervalSpin = nullptr;
    QLineEdit *m_nameEdit = nullptr;
    QPushButton *m_sendNowBtn = nullptr;

    QTableWidget *m_rows = nullptr;
    QPushButton *m_startListBtn = nullptr;
    QPushButton *m_stopListBtn = nullptr;
    QSpinBox *m_listIntervalSpin = nullptr;
    QLabel *m_listStatusLabel = nullptr;

    bool m_listRunning = false;
    bool m_listActive = false;   ///< 列表发送协程是否仍存活（未退出前不能覆盖 Task）
    bool m_formRunning = false;
    bool m_formActive = false;   ///< 单帧发送协程是否仍存活
    co::Task m_listLoop;
    co::Task m_formLoop;
};

#endif // CANMASTER_VIEWS_SENDVIEW_H
