#ifndef CANMASTER_APP_BUSSESSION_H
#define CANMASTER_APP_BUSSESSION_H

#include <QMetaType>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>
#include <thread>

#include "UdsResponder.h"
#include "VirtualCan.h"
#include "model/TraceFrame.h"

Q_DECLARE_METATYPE(TraceFrame)

/// 一次发送请求（普通发送视图与 DBC 发送视图共用）
struct CanSendRequest {
    quint32    id = 0;
    bool       extended = false;   ///< 扩展帧
    bool       fd = false;         ///< CAN FD
    bool       remote = false;     ///< 远程帧（RTR）
    int        dlc = 0;            ///< 期望 DLC；数据帧取 data.size()
    QByteArray data;
};

/*!
 * \brief 虚拟总线会话：连接生命周期 + 接收线程 + Rx/Tx 轨迹广播
 *
 * 设计要点：
 *  - 全进程只有一个会话（虚拟总线同一时刻只连接一根），各视图只订阅信号，
 *    不直接持有 VC_Handle，避免"谁负责关闭"的耦合；
 *  - 接收线程按 20ms / 256 帧成批把轨迹投递到 GUI 线程（一次 invokeMethod），
 *    视图侧再做协程分批入表，避免每帧一次事件循环唤醒；
 *  - Tx 与 Rx 走同一条轨迹流，CAN 视图据此计算响应时间；
 *  - UDS 应答仍在接收线程内完成（配置读写自带互斥）。
 */
class BusSession : public QObject
{
    Q_OBJECT

public:
    static BusSession &instance();

    bool isOpen() const { return m_handle != nullptr; }
    QString busName() const { return m_busName; }

    bool open(const QString &busName, QString *error);
    void close();

    /// 发送一帧；成功后会以 Tx 方向记入轨迹流
    bool sendFrame(const CanSendRequest &request, QString *error);

    UdsConfig udsConfig() const;
    void setUdsConfig(const UdsConfig &config);

signals:
    /// 一批轨迹帧 + 同期日志（GUI 线程发出，直接连接即可）
    void framesLogged(const QVector<TraceFrame> &frames, const QStringList &messages);
    void connectionChanged(bool open, const QString &busName);

private:
    explicit BusSession(QObject *parent = nullptr);
    ~BusSession() override;

    void receiveLoop();
    void deliverBatch(const QVector<TraceFrame> &frames, const QStringList &messages);
    void log(const QString &text);

    VC_Handle *m_handle = nullptr;
    QString m_busName;
    std::atomic_bool m_running{false};
    std::thread m_rxThread;
    std::atomic<quint64> m_seq{0};
    UdsResponder m_uds;
};

#endif // CANMASTER_APP_BUSSESSION_H
