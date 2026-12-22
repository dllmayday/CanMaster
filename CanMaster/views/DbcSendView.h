#ifndef CANMASTER_VIEWS_DBCSENDVIEW_H
#define CANMASTER_VIEWS_DBCSENDVIEW_H

#include <QByteArray>
#include <QHash>
#include <QString>
#include <QVector>
#include <QWidget>

#include "app/Co.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;
class QTableWidget;

namespace as::dbc {
class DbcDatabase;
class Message;
}

/// 发送队列的一项（放在类外，moc 不支持 Q_OBJECT 类内的嵌套类型）
struct DbcSendQueueItem {
    QString   name;
    quint32   id = 0;
    bool      extended = false;
    bool      fd = false;
    int       dlc = 8;
    QHash<QString, double> values;   ///< 信号名 → 物理值
    QByteArray payload;
};

/*!
 * \brief DBC 发送视图：报文列表 + 发送队列 + 信号表
 *
 * 交互链路：左侧选报文 → 加入发送队列 → 选中队列行后下方列出全部信号 →
 * 修改"物理值"（或值描述）即按 SavvyCAN DBC 编辑器的位序算法重新拼装该行数据，
 * 队列行实时显示最新数据 HEX。
 *
 * 周期发送由协程完成：每轮遍历队列各行发送一次，轮间隔取自工具条，
 * 期间界面（停靠拖动、信号编辑）保持响应。
 */
class DbcSendView : public QWidget
{
    Q_OBJECT

public:
    explicit DbcSendView(QWidget *parent = nullptr);
    ~DbcSendView() override;

    void setDatabase(const as::dbc::DbcDatabase *database);

signals:
    void requestLoadDbc();
    void logMessage(const QString &text);

private:
    void buildUi();
    void refreshMessageList();
    void addSelectedMessageToQueue();
    void removeSelectedQueueRow();
    void rebuildQueueTable();
    void updateQueueRow(int index);
    void showSignals(int queueRow);
    void onSignalItemChanged(int signalRow, int column);

    bool sendQueueItem(int index, QString *error);
    void sendOnce();
    void startLoopSend();
    void stopSend();
    co::Task sendLoop(int intervalMs);

    const as::dbc::DbcDatabase *m_db = nullptr;
    QVector<const as::dbc::Message *> m_messageIndex;
    QVector<DbcSendQueueItem> m_queue;
    int m_currentQueueRow = -1;
    bool m_signalUpdating = false;

    QLineEdit *m_filterEdit = nullptr;
    QLabel *m_fileLabel = nullptr;
    QTableWidget *m_messageTable = nullptr;
    QTableWidget *m_queueTable = nullptr;
    QTableWidget *m_signalTable = nullptr;
    QSpinBox *m_repeatSpin = nullptr;
    QSpinBox *m_intervalSpin = nullptr;
    QPushButton *m_sendBtn = nullptr;
    QPushButton *m_stopBtn = nullptr;
    QLabel *m_statusLabel = nullptr;

    bool m_running = false;
    bool m_loopActive = false;   ///< 发送协程是否仍存活（退出前不能覆盖 Task）
    quint64 m_totalSent = 0;
    co::Task m_loop;
};

#endif // CANMASTER_VIEWS_DBCSENDVIEW_H
