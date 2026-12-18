#ifndef AS_DBC_DATABASE_H
#define AS_DBC_DATABASE_H

#include <QByteArray>
#include <QHash>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QVector>

#include <memory>

#include "dbc/DbcTypes.h"

// 跨 DLL 导出宏：DbcDatabase 编译进 As_dbc.dll，
// 使用方（DbcViewer / 主程序 / 后续实时报文关联显示）通过导入库调用。
#if defined(AS_DBC_LIBRARY)
#  define AS_DBC_EXPORT Q_DECL_EXPORT
#else
#  define AS_DBC_EXPORT Q_DECL_IMPORT
#endif

// 前置声明：dbcppp 的类型只在 .cpp 里使用。
// 这样包含本头的翻译单元不会被拖入第三方模板，也不需要第三方的 include 路径。
namespace dbcppp {
class INetwork;
class IMessage;
}

namespace as::dbc {

/*!
 * \brief DBC 文件解析 + 报文解码（dbcppp 适配层，As_dbc.dll）
 *
 * 设计目标：
 *  - 解析一次、只读共享：loadFromFile() 之后所有查询都是 const，
 *    可被多个线程同时 decode()（内部无状态、无锁）。
 *  - 与 Qt GUI 无关，可被任何工程（Hod / PressurePad / 测试工程）直接复用；
 *    界面层只负责把 DecodeResult 映射成自己的数据结构。
 *  - 解码入口同时提供 "按 ID" 与 "按 Message 引用" 两种形式：
 *    实时链路已经按 ID 建好索引时用前者，批量回放时用后者少一次哈希查找。
 *
 * 实现分工：
 *  - 语法解析、位域提取、float 重解释、多路复用判定全部交给预编译 dbcppp，
 *    本类只做三件事：把 INetwork 映射成 Qt 友好的值类型、
 *    建 ID 索引、把解码结果翻译成 DecodeResult。
 *  - dbcppp 按 CANdb++ 的规范节次顺序做严格文法校验
 *    （CM_ → BA_DEF_ → BA_ → VAL_ → SIG_VALTYPE_ → SG_MUL_VAL_），
 *    手工乱序的 DBC 会解析失败并给出出错行号，这是上游的既定行为。
 *
 * 已覆盖：VERSION / NS_ / BS_ / BU_ / BO_ / BO_TX_BU_ / SG_（含 M、mN）/
 *         CM_(BO_/SG_) / VAL_ / VAL_TABLE_ / SIG_VALTYPE_(float/double) /
 *         BA_（GenMsgCycleTime、VFrameFormat）/ SG_MUL_VAL_（解析但本层未建模）
 */
class AS_DBC_EXPORT DbcDatabase
{
public:
    /// 解析统计，供界面显示"解析结果 / 未支持项"
    struct ParseStats {
        int statementCount   = 0;    ///< 参与解析的非空语句行数（近似值）
        int messageCount      = 0;
        int signalCount       = 0;
        int duplicateIdCount  = 0;   ///< 重复 ID（保留首条）
        QMap<QString, int> unhandled; ///< 已解析但本层未建模的语法 → 条数
    };

    DbcDatabase();
    ~DbcDatabase();

    // 持有 dbcppp 网络对象，禁止拷贝（需要复制请重新 loadFromFile）
    DbcDatabase(const DbcDatabase &) = delete;
    DbcDatabase &operator=(const DbcDatabase &) = delete;

    // ── 解析 ────────────────────────────────────────────────
    /// 解析 DBC 文件；失败时返回 false，错误信息见 lastError()
    bool loadFromFile(const QString &filePath);
    void clear();

    // ── 查询（loadFromFile 之后均为 const/线程安全）───────────
    bool isLoaded() const { return m_loaded; }
    bool isEmpty() const { return m_messages.isEmpty(); }
    QString filePath() const { return m_filePath; }
    QString version() const { return m_version; }
    const QStringList &nodes() const { return m_nodes; }
    const QVector<Message> &messages() const { return m_messages; }
    const Message *messageAt(int index) const;
    /// 按 ID 查找；isExtended 不匹配时会退回另一个标志位再试一次
    /// （DBC 里漏写 0x80000000 标志的扩展帧很常见）
    const Message *messageById(quint32 id, bool isExtended) const;
    int messageIndexById(quint32 id, bool isExtended) const;
    QString lastError() const { return m_lastError; }
    const ParseStats &stats() const { return m_stats; }

    // ── 解码（后续实时报文复用同一入口）──────────────────────
    DecodeResult decode(quint32 id, bool isExtended, const quint8 *data, int len) const;
    DecodeResult decode(quint32 id, bool isExtended, const QByteArray &data) const;
    DecodeResult decode(const Message &msg, const quint8 *data, int len) const;
    DecodeResult decode(const Message &msg, const QByteArray &data) const;

    /// 独立位域提取（不依赖 dbcppp，便于单元测试交叉校验解码结果）：
    /// 成功返回 true，越界返回 false
    static bool extractRawBits(const quint8 *data, int len, const Signal &signal, quint64 *rawOut);

private:
    void resetState();
    /// 我们下标的 Message → dbcppp 网络里的 IMessage；找不到返回 nullptr
    const dbcppp::IMessage *externalMessage(quint32 id, bool isExtended) const;
    int extIndexOf(quint32 id, bool isExtended) const;

    QString          m_filePath;
    QString          m_version;
    QString          m_lastError;
    QStringList      m_nodes;
    QVector<Message> m_messages;
    QVector<int>     m_extIndex;   ///< 与 m_messages 同下标 → dbcppp Messages_Get 下标
    QHash<quint32, int> m_index;   ///< key = id | (extended ? 0x80000000 : 0)
    ParseStats       m_stats;
    bool             m_loaded = false;

    std::unique_ptr<dbcppp::INetwork> m_network;  ///< dbcppp 解析结果，decode 时按索引取信号
};

} // namespace as::dbc

#endif // AS_DBC_DATABASE_H
