#ifndef UDSRESPONDER_H
#define UDSRESPONDER_H

#include "VirtualCan.h"

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QMutex>
#include <QString>
#include <cstdint>
#include <functional>

/// 一条 UDS 请求 → 完整响应 的映射
/// request : UDS 请求净荷（含 SID 与服务参数，如 22 F1 89）
/// response: 完整 UDS 响应净荷（含响应 SID，如 62 F1 89 31 2E 30 2E 30 或负响应 7F xx xx）
struct UdsEntry {
    QByteArray request;
    QByteArray response;
};

/// UDS 响应配置（CanMaster 界面编辑 / 从 virtual_profiles JSON 导入）
struct UdsConfig {
    uint32_t reqCanId  = 0x6BC;   ///< Tester → ECU（CanMaster 监听此 ID）
    uint32_t resCanId  = 0x6DC;   ///< ECU → Tester（CanMaster 回复此 ID）
    bool     isFdMode  = false;   ///< ISO-TP 分帧按 CAN-FD 规则（经典 CAN 为 8 字节填充）
    QList<UdsEntry> entries;
};

/// 单帧请求处理结果（用于界面日志）
struct UdsReplyInfo {
    bool       matched    = false;
    QByteArray request;           ///< 重组后的 UDS 请求净荷
    QByteArray response;          ///< 匹配到的完整响应净荷
    int        framesSent = 0;    ///< 实际回放到总线的 CAN/CAN-FD 帧数
};

/*!
 * \brief 虚拟 ECU 的 UDS 应答器（ISO-TP Normal 寻址，无地址扩展字节）
 *
 * 监听 reqCanId 方向：
 *   - 重组单帧（SF）或首帧+连续帧（FF+CF）请求，收到 FF 时回 FC.Continue
 *   - 请求完整后按配置表查找；命中则以 resCanId 回放 SF 或 FF+CF 响应
 *   - 支持经典 CAN（8 字节，0xAA 填充）与 CAN-FD（SF≤62 / CF≤63 字节）
 *
 * 响应端不等待流控：FF 后直接连续发送所有 CF（虚拟总线无损队列，Tester
 * 收到 FF 后会自行发 FC，其接收顺序不受影响），因此无需在应答线程阻塞等待。
 */
class UdsResponder
{
public:
    UdsResponder() = default;

    void setConfig(const UdsConfig &config);
    UdsConfig config() const;

    /// 处理一帧总线接收帧；send 用于把响应/流控帧写回虚拟总线
    UdsReplyInfo handleFrame(const VC_Frame &frame,
                             const std::function<void(const VC_Frame &)> &send);
    void reset();

    /// 规范化 UDS 报文为不含分隔符的大写十六进制（"22F189"）
    static QString normalizedHex(const QByteArray &bytes);

private:
    bool findResponse(const QByteArray &request, QByteArray &response) const;
    void sendFlowControl(const std::function<void(const VC_Frame &)> &send);
    int  sendResponse(const QByteArray &response,
                      const std::function<void(const VC_Frame &)> &send);
    VC_Frame buildFrame(uint32_t canId, const uint8_t *data, int len, bool fd) const;

    static int maxSingleData(bool fd)      { return fd ? 62 : 7; }
    static int maxFirstData(bool fd)       { return fd ? 62 : 6; }
    static int maxConsecutiveData(bool fd) { return fd ? 63 : 7; }

    mutable QMutex m_mutex;
    UdsConfig m_cfg;
    QHash<QString, QByteArray> m_map;   // normalized request hex → full response

    // 多帧请求接收状态（ECU 侧串行处理）
    bool       m_rxActive = false;
    quint16    m_rxTotal  = 0;
    quint8     m_rxSn     = 1;
    QByteArray m_rxBuf;
};

#endif // UDSRESPONDER_H
