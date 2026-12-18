#include <QApplication>
#include <QMainWindow>
#include <QComboBox>
#include <QPushButton>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QHeaderView>
#include <QFileDialog>
#include <QMessageBox>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QDateTime>
#include <QMetaObject>
#include <atomic>
#include <cmath>
#include <cstring>
#include <thread>

#include "VirtualCan.h"
#include "dbc/DbcDatabase.h"
#include "UdsResponder.h"
#include "UdsConfigDialog.h"

using namespace as::dbc;

/// 按 DBC 信号定义把物理值编码进报文（Intel / Motorola 位序）
static bool putSignal(QByteArray &bytes, const Signal &s, double physical)
{
    if (s.length < 1 || s.length > 64)
        return false;
    const double rv = (physical - s.offset) / s.factor;
    if (!std::isfinite(rv))
        return false;
    const quint64 raw = static_cast<quint64>(static_cast<qint64>(std::llround(rv)));
    const int n = bytes.size() * 8;

    for (int i = 0; i < s.length; ++i) {
        int pos = 0;
        if (s.isBigEndian()) {
            int b = s.startBit;
            for (int k = 0; k < i; ++k)
                b = (b % 8 == 0) ? b + 15 : b - 1;
            pos = b;
        } else {
            pos = s.startBit + i;
        }
        if (pos < 0 || pos >= n)
            return false;

        const int bit = s.isBigEndian()
            ? static_cast<int>((raw >> (s.length - 1 - i)) & 1)
            : static_cast<int>((raw >> i) & 1);
        const int byte = pos / 8;
        const int bitInByte = s.isBigEndian() ? 7 - (pos % 8) : pos % 8;
        unsigned char v = static_cast<unsigned char>(bytes[byte]);
        v = static_cast<unsigned char>((v & ~(1u << bitInByte)) | (bit << bitInByte));
        bytes[byte] = static_cast<char>(v);
    }
    return true;
}

class MainWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr)
        : QMainWindow(parent)
    {
        buildUi();
    }

    ~MainWindow() override
    {
        if (m_bus) {
            m_running.store(false);
            if (m_rxThread.joinable())
                m_rxThread.join();
            VC_Close(m_bus);
            m_bus = nullptr;
        }
    }

private:
    void buildUi()
    {
        setWindowTitle(QStringLiteral("Virtual CAN - CanMaster"));
        resize(1100, 700);

        auto *w = new QWidget(this);
        auto *v = new QVBoxLayout(w);

        // ── 顶部：总线连接 / DBC / UDS 配置 ──
        auto *top = new QHBoxLayout();
        m_busNameCombo = new QComboBox(this);
        m_busNameCombo->setEditable(true);
        m_busNameCombo->addItem(QStringLiteral("Default"));
        m_connectBtn = new QPushButton(QStringLiteral("连接总线"), this);
        auto *dbcBtn = new QPushButton(QStringLiteral("导入 DBC"), this);
        m_udsBtn = new QPushButton(QStringLiteral("UDS响应配置"), this);
        m_udsBtn->setToolTip(QStringLiteral("配置通用 UDS 响应，或直接导入 virtual_profiles JSON 的 udsResponses"));
        top->addWidget(new QLabel(QStringLiteral("总线"), this));
        top->addWidget(m_busNameCombo);
        top->addWidget(m_connectBtn);
        top->addWidget(dbcBtn);
        top->addWidget(m_udsBtn);
        top->addStretch(1);
        v->addLayout(top);

        // ── 原始报文发送 ──
        auto *sendRow = new QHBoxLayout();
        m_frameTypeCombo = new QComboBox(this);
        m_frameTypeCombo->addItem(QStringLiteral("CAN"), 0);
        m_frameTypeCombo->addItem(QStringLiteral("CAN 扩展帧"), VC_FLAG_EXT);
        m_frameTypeCombo->addItem(QStringLiteral("CAN FD"), VC_FLAG_FD);
        m_frameTypeCombo->addItem(QStringLiteral("CAN FD 扩展帧"), VC_FLAG_FD | VC_FLAG_EXT);
        m_idEdit = new QLineEdit(QStringLiteral("0x123"), this);
        m_dataEdit = new QLineEdit(QStringLiteral("01 02 03 04"), this);
        auto *sendBtn = new QPushButton(QStringLiteral("发送原始报文"), this);
        sendRow->addWidget(m_frameTypeCombo);
        sendRow->addWidget(new QLabel(QStringLiteral("ID"), this));
        sendRow->addWidget(m_idEdit);
        sendRow->addWidget(new QLabel(QStringLiteral("Data HEX"), this));
        sendRow->addWidget(m_dataEdit, 1);
        sendRow->addWidget(sendBtn);
        v->addLayout(sendRow);

        // ── 按 DBC 信号发送 ──
        auto *dbcRow = new QHBoxLayout();
        m_msgBox = new QComboBox(this);
        m_sigEdit = new QLineEdit(this);
        m_sigEdit->setPlaceholderText(QStringLiteral("信号名"));
        m_valueEdit = new QLineEdit(this);
        m_valueEdit->setPlaceholderText(QStringLiteral("物理值"));
        auto *dbcSendBtn = new QPushButton(QStringLiteral("按 DBC 发送"), this);
        dbcRow->addWidget(m_msgBox, 3);
        dbcRow->addWidget(m_sigEdit, 2);
        dbcRow->addWidget(m_valueEdit, 1);
        dbcRow->addWidget(dbcSendBtn);
        v->addLayout(dbcRow);

        // ── 接收表格 ──
        m_table = new QTableWidget(0, 6, this);
        m_table->setHorizontalHeaderLabels(
            { QStringLiteral("时间"), QStringLiteral("CAN ID"), QStringLiteral("类型"),
              QStringLiteral("长度"), QStringLiteral("数据"), QStringLiteral("DBC 信号解码") });
        m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        m_table->horizontalHeader()->setStretchLastSection(true);
        v->addWidget(m_table, 4);

        // ── 日志 ──
        m_log = new QPlainTextEdit(this);
        m_log->setReadOnly(true);
        v->addWidget(m_log, 1);

        setCentralWidget(w);

        connect(m_connectBtn, &QPushButton::clicked, this, [this]() { toggleConnection(); });
        connect(dbcBtn, &QPushButton::clicked, this, [this]() { loadDbc(); });
        connect(m_udsBtn, &QPushButton::clicked, this, [this]() { openUdsConfig(); });
        connect(sendBtn, &QPushButton::clicked, this, [this]() { if (m_bus) sendRaw(); });
        connect(dbcSendBtn, &QPushButton::clicked, this, [this]() { if (m_bus) sendByDbc(); });
        connect(m_msgBox, &QComboBox::currentIndexChanged, this, [this](int i) {
            if (i < 0 || !m_dbc.isLoaded())
                return;
            const quint32 id = m_msgBox->currentData().toUInt();
            for (const auto &m : m_dbc.messages()) {
                if (m.id == id) {
                    m_sigEdit->setText(m.signalList.isEmpty() ? QString() : m.signalList.first().name);
                    break;
                }
            }
        });
    }

    void addLog(const QString &msg)
    {
        m_log->appendPlainText(QDateTime::currentDateTime().toString("hh:mm:ss.zzz ") + msg);
    }

    // ── 总线连接 / 断开 ──
    void toggleConnection()
    {
        if (!m_bus) {
            const QByteArray busName = m_busNameCombo->currentText().toLocal8Bit();
            if (VC_Open(busName.constData(), &m_bus) != VC_OK) {
                m_bus = nullptr;
                addLog(QStringLiteral("连接虚拟总线失败：%1")
                           .arg(QString::fromLocal8Bit(VC_GetLastError())));
                return;
            }
            m_uds.reset();
            m_running.store(true);
            m_rxThread = std::thread([this]() { receiveLoop(); });
            m_connectBtn->setText(QStringLiteral("断开总线"));
            addLog(QStringLiteral("总线已连接：%1").arg(QString::fromLocal8Bit(busName)));

            const UdsConfig c = m_uds.config();
            if (c.entries.isEmpty()) {
                addLog(QStringLiteral("UDS 应答尚未配置（点击「UDS响应配置」添加或导入 Profile JSON）"));
            } else {
                addLog(QStringLiteral("UDS 应答已就绪：请求 ID=0x%1，响应 ID=0x%2，帧格式=%3，条目=%4")
                           .arg(c.reqCanId, 0, 16).arg(c.resCanId, 0, 16)
                           .arg(c.isFdMode ? QStringLiteral("CAN FD") : QStringLiteral("经典 CAN"))
                           .arg(c.entries.size()));
            }
        } else {
            m_running.store(false);
            if (m_rxThread.joinable())
                m_rxThread.join();
            VC_Close(m_bus);
            m_bus = nullptr;
            m_connectBtn->setText(QStringLiteral("连接总线"));
            addLog(QStringLiteral("总线已断开"));
        }
    }

    // ── UDS 响应配置对话框 ──
    void openUdsConfig()
    {
        UdsConfigDialog dlg(m_uds.config(), this);
        if (dlg.exec() != QDialog::Accepted)
            return;
        m_uds.setConfig(dlg.config());
        const UdsConfig c = m_uds.config();
        addLog(QStringLiteral("UDS 响应配置已更新：请求 ID=0x%1，响应 ID=0x%2，帧格式=%3，条目=%4")
                   .arg(c.reqCanId, 0, 16).arg(c.resCanId, 0, 16)
                   .arg(c.isFdMode ? QStringLiteral("CAN FD") : QStringLiteral("经典 CAN"))
                   .arg(c.entries.size()));
    }

    // ── DBC 导入 ──
    void loadDbc()
    {
        const QString p = QFileDialog::getOpenFileName(
            this, QStringLiteral("导入 DBC"), QString(), QStringLiteral("DBC (*.dbc)"));
        if (p.isEmpty())
            return;
        if (!m_dbc.loadFromFile(p)) {
            QMessageBox::critical(this, QStringLiteral("DBC 导入失败"), m_dbc.lastError());
            return;
        }
        m_msgBox->clear();
        for (const auto &m : m_dbc.messages())
            m_msgBox->addItem(QStringLiteral("%1 %2").arg(m.idText(), m.name), m.id);
        addLog(QStringLiteral("DBC 已导入：%1 条报文").arg(m_dbc.messages().size()));
    }

    // ── 发送原始报文 ──
    void sendRaw()
    {
        VC_Frame f{};
        bool ok = false;
        f.id = m_idEdit->text().toUInt(&ok, 0);
        if (!ok) {
            addLog(QStringLiteral("CAN ID 格式错误"));
            return;
        }
        f.flags = static_cast<uint8_t>(m_frameTypeCombo->currentData().toUInt());
        const QByteArray d = QByteArray::fromHex(m_dataEdit->text().toLatin1());
        if (d.size() > 64) {
            addLog(QStringLiteral("数据长度超过 64 字节"));
            return;
        }
        f.length = static_cast<uint8_t>(d.size());
        f.dlc = f.length;
        std::memcpy(f.data, d.constData(), static_cast<size_t>(d.size()));

        if (VC_Send(m_bus, &f) != VC_OK)
            addLog(QStringLiteral("发送失败：%1").arg(QString::fromLocal8Bit(VC_GetLastError())));
        else
            addLog(QStringLiteral("TX %1 [%2] %3")
                       .arg(QString::number(f.id, 16).toUpper())
                       .arg(f.length)
                       .arg(m_dataEdit->text()));
    }

    // ── 按 DBC 信号发送（编码单信号后发整帧，用于模拟 profile txFrames 的普通 CAN 发送）──
    void sendByDbc()
    {
        const int idx = m_msgBox->currentIndex();
        if (idx < 0 || !m_dbc.isLoaded())
            return;
        const Message *m = m_dbc.messageById(m_msgBox->currentData().toUInt(), false);
        if (!m) {
            for (const auto &x : m_dbc.messages()) {
                if (x.id == m_msgBox->currentData().toUInt()) {
                    m = &x;
                    break;
                }
            }
        }
        if (!m)
            return;

        QByteArray data(m->dlc, '\0');
        if (m->isFd && data.size() > 64)
            data.resize(64);
        if (!m_sigEdit->text().isEmpty()) {
            const Signal *s = m->findSignal(m_sigEdit->text());
            bool ok = false;
            const double v = m_valueEdit->text().toDouble(&ok);
            if (!s || !ok || !putSignal(data, *s, v)) {
                addLog(QStringLiteral("DBC 信号编码失败：检查信号名、数值、位长度或 DLC"));
                return;
            }
        }

        VC_Frame f{};
        f.id = m->id;
        f.flags = static_cast<uint8_t>((m->isExtended ? VC_FLAG_EXT : 0) | (m->isFd ? VC_FLAG_FD : 0));
        f.length = static_cast<uint8_t>(data.size());
        f.dlc = f.length;
        std::memcpy(f.data, data.constData(), static_cast<size_t>(data.size()));

        if (VC_Send(m_bus, &f) == VC_OK)
            addLog(QStringLiteral("DBC TX %1 %2")
                       .arg(m->name, QString::fromLatin1(data.toHex(' ')).toUpper()));
        else
            addLog(QString::fromLocal8Bit(VC_GetLastError()));
    }

    // ── 接收线程：显示 CAN 帧 + 回放 UDS 响应 ──
    void receiveLoop()
    {
        while (m_running.load()) {
            VC_Frame f{};
            if (VC_Receive(m_bus, &f, 100) != VC_OK)
                continue;

            // UDS 应答（按配置回放；可能在总线另一端的测试上位机正在等响应）
            const UdsReplyInfo reply = m_uds.handleFrame(f, [this](const VC_Frame &out) {
                if (m_bus)
                    VC_Send(m_bus, &out);
            });

            QMetaObject::invokeMethod(this, [this, f, reply]() {
                const QString bytes = QString::fromLatin1(
                    QByteArray(reinterpret_cast<const char *>(f.data), f.length).toHex(' ')).toUpper();
                QString desc;
                if (m_dbc.isLoaded()) {
                    const auto r = m_dbc.decode(f.id, (f.flags & VC_FLAG_EXT) != 0,
                                                reinterpret_cast<const quint8 *>(f.data), f.length);
                    if (r.ok) {
                        for (const auto &s : r.signalValues)
                            desc += QStringLiteral(" %1=%2%3")
                                        .arg(s.name, formatNumber(s.physical), s.unit);
                    }
                }
                const int row = m_table->rowCount();
                m_table->insertRow(row);
                const QStringList cols{
                    QDateTime::currentDateTime().toString(QStringLiteral("hh:mm:ss.zzz")),
                    QStringLiteral("0x%1").arg(f.id, 0, 16).toUpper(),
                    (f.flags & VC_FLAG_FD) ? QStringLiteral("CAN FD") : QStringLiteral("CAN"),
                    QString::number(f.length),
                    bytes,
                    desc
                };
                for (int c = 0; c < cols.size(); ++c)
                    m_table->setItem(row, c, new QTableWidgetItem(cols[c]));
                if (row > 2000)
                    m_table->removeRow(0);
                addLog(QStringLiteral("RX 0x%1 %2").arg(f.id, 0, 16).arg(desc));

                if (!reply.request.isEmpty()) {
                    const QString reqHex = QString::fromLatin1(reply.request.toHex(' ')).toUpper();
                    if (reply.matched) {
                        const QString respHex = QString::fromLatin1(reply.response.toHex(' ')).toUpper();
                        addLog(QStringLiteral("UDS 请求 [%1] → 回放响应 [%2]（%3 帧）")
                                   .arg(reqHex, respHex).arg(reply.framesSent));
                    } else {
                        addLog(QStringLiteral("UDS 请求 [%1] 未配置响应，已忽略").arg(reqHex));
                    }
                }
            }, Qt::QueuedConnection);
        }
    }

private:
    VC_Handle *m_bus = nullptr;
    DbcDatabase m_dbc;
    UdsResponder m_uds;

    std::atomic_bool m_running{false};
    std::thread m_rxThread;

    QComboBox *m_busNameCombo = nullptr;
    QComboBox *m_frameTypeCombo = nullptr;
    QComboBox *m_msgBox = nullptr;
    QLineEdit *m_idEdit = nullptr;
    QLineEdit *m_dataEdit = nullptr;
    QLineEdit *m_sigEdit = nullptr;
    QLineEdit *m_valueEdit = nullptr;
    QPlainTextEdit *m_log = nullptr;
    QTableWidget *m_table = nullptr;
    QPushButton *m_connectBtn = nullptr;
    QPushButton *m_udsBtn = nullptr;
};

#include "main.moc"

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    MainWindow w;
    w.show();
    return app.exec();
}
