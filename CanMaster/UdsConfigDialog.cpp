#include "UdsConfigDialog.h"

#include <QComboBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>
#include <algorithm>
#include <functional>

namespace {

bool isHexChar(QChar ch)
{
    const ushort c = ch.toLower().unicode();
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

/// 去掉所有空白后的十六进制解析；非法字符/奇数长度返回 false
QByteArray parseHexFlexible(const QString &text, bool *ok = nullptr)
{
    QString s;
    for (const QChar ch : text) {
        if (ch.isSpace())
            continue;
        s.append(ch);
    }
    if (s.isEmpty() || (s.size() % 2) != 0) {
        if (ok) *ok = false;
        return {};
    }
    for (const QChar ch : s) {
        if (!isHexChar(ch)) {
            if (ok) *ok = false;
            return {};
        }
    }
    if (ok) *ok = true;
    return QByteArray::fromHex(s.toLatin1());
}

/// 请求 key 规范化：只保留十六进制字符（如 "22:F1:89" → "22F189"）
QString keyHexDigits(const QString &key)
{
    QString out;
    for (const QChar ch : key) {
        if (isHexChar(ch))
            out.append(ch.toUpper());
    }
    return out;
}

QString formatHex(const QByteArray &bytes)
{
    return QString::fromLatin1(bytes.toHex(' ')).toUpper();
}

} // namespace

UdsConfigDialog::UdsConfigDialog(const UdsConfig &current, QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(QStringLiteral("UDS 响应配置"));
    resize(820, 520);

    auto *root = new QVBoxLayout(this);

    // ── 顶部：CAN ID / 帧格式 ──
    auto *topRow = new QHBoxLayout();
    topRow->addWidget(new QLabel(QStringLiteral("UDS 请求 CAN ID"), this));
    m_reqIdEdit = new QLineEdit(QStringLiteral("0x%1").arg(current.reqCanId & 0x1FFFFFFFu, 0, 16).toUpper(), this);
    m_reqIdEdit->setFixedWidth(110);
    m_reqIdEdit->setToolTip(QStringLiteral("Tester → ECU 方向（CanMaster 监听并应答）；支持 0x 前缀十六进制"));
    topRow->addWidget(m_reqIdEdit);

    topRow->addSpacing(16);
    topRow->addWidget(new QLabel(QStringLiteral("UDS 响应 CAN ID"), this));
    m_resIdEdit = new QLineEdit(QStringLiteral("0x%1").arg(current.resCanId & 0x1FFFFFFFu, 0, 16).toUpper(), this);
    m_resIdEdit->setFixedWidth(110);
    m_resIdEdit->setToolTip(QStringLiteral("ECU → Tester 方向（CanMaster 回放响应）"));
    topRow->addWidget(m_resIdEdit);

    topRow->addSpacing(16);
    topRow->addWidget(new QLabel(QStringLiteral("ISO-TP 帧格式"), this));
    m_frameModeCombo = new QComboBox(this);
    m_frameModeCombo->addItem(QStringLiteral("经典 CAN"), false);
    m_frameModeCombo->addItem(QStringLiteral("CAN FD"), true);
    m_frameModeCombo->setCurrentIndex(current.isFdMode ? 1 : 0);
    topRow->addWidget(m_frameModeCombo);
    topRow->addStretch(1);
    root->addLayout(topRow);

    auto *tip = new QLabel(
        QStringLiteral("响应报文填完整的 UDS 响应净荷（含响应 SID）；导入 Profile JSON 时 "
                       "按原 udsResponses 规则自动补齐 0x40 正响应 SID 与 22/2E 回显 RID。"), this);
    tip->setWordWrap(true);
    tip->setStyleSheet(QStringLiteral("color:#666;"));
    root->addWidget(tip);

    // ── 配置表格 ──
    m_table = new QTableWidget(0, 2, this);
    m_table->setHorizontalHeaderLabels(
        { QStringLiteral("请求报文 (HEX)"), QStringLiteral("完整响应报文 (HEX，含响应 SID)") });
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_table->setColumnWidth(0, 240);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed
                             | QAbstractItemView::AnyKeyPressed);
    root->addWidget(m_table, 1);

    for (const UdsEntry &entry : current.entries)
        appendRow(entry.request, entry.response);

    // ── 按钮行 ──
    auto *btnRow = new QHBoxLayout();
    auto *addBtn = new QPushButton(QStringLiteral("添加行"), this);
    auto *delBtn = new QPushButton(QStringLiteral("删除选中行"), this);
    auto *clearBtn = new QPushButton(QStringLiteral("清空"), this);
    auto *importBtn = new QPushButton(QStringLiteral("导入 Profile JSON..."), this);
    btnRow->addWidget(addBtn);
    btnRow->addWidget(delBtn);
    btnRow->addWidget(clearBtn);
    btnRow->addWidget(importBtn);
    btnRow->addStretch(1);
    auto *okBtn = new QPushButton(QStringLiteral("确定"), this);
    auto *cancelBtn = new QPushButton(QStringLiteral("取消"), this);
    okBtn->setDefault(true);
    btnRow->addWidget(okBtn);
    btnRow->addWidget(cancelBtn);
    root->addLayout(btnRow);

    connect(addBtn, &QPushButton::clicked, this, &UdsConfigDialog::addRow);
    connect(delBtn, &QPushButton::clicked, this, &UdsConfigDialog::removeSelectedRows);
    connect(clearBtn, &QPushButton::clicked, this, &UdsConfigDialog::clearRows);
    connect(importBtn, &QPushButton::clicked, this, &UdsConfigDialog::importProfileJson);
    connect(okBtn, &QPushButton::clicked, this, &UdsConfigDialog::accept);
    connect(cancelBtn, &QPushButton::clicked, this, &QDialog::reject);
}

void UdsConfigDialog::appendRow(const QByteArray &request, const QByteArray &response)
{
    const int row = m_table->rowCount();
    m_table->insertRow(row);
    m_table->setItem(row, 0, new QTableWidgetItem(formatHex(request)));
    m_table->setItem(row, 1, new QTableWidgetItem(formatHex(response)));
}

bool UdsConfigDialog::appendOrUpdateRow(const QByteArray &request, const QByteArray &response)
{
    const QString reqNorm = QString::fromLatin1(request.toHex()).toUpper();
    for (int r = 0; r < m_table->rowCount(); ++r) {
        const QTableWidgetItem *it = m_table->item(r, 0);
        if (!it)
            continue;
        if (keyHexDigits(it->text()).toUpper() == reqNorm) {
            if (!m_table->item(r, 1))
                m_table->setItem(r, 1, new QTableWidgetItem());
            m_table->item(r, 1)->setText(formatHex(response));
            return false;
        }
    }
    appendRow(request, response);
    return true;
}

void UdsConfigDialog::addRow()
{
    const int row = m_table->rowCount();
    appendRow(QByteArray(), QByteArray());
    m_table->setCurrentCell(row, 0);
    m_table->editItem(m_table->item(row, 0));
}

void UdsConfigDialog::removeSelectedRows()
{
    QList<int> rows;
    const auto selected = m_table->selectionModel()->selectedRows();
    for (const QModelIndex &idx : selected)
        rows.append(idx.row());
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (int r : rows) {
        if (r >= 0 && r < m_table->rowCount())
            m_table->removeRow(r);
    }
}

void UdsConfigDialog::clearRows()
{
    if (m_table->rowCount() == 0)
        return;
    const auto ret = QMessageBox::question(this, QStringLiteral("清空 UDS 响应"),
                                           QStringLiteral("确定清空所有已配置的 UDS 响应吗？"));
    if (ret == QMessageBox::Yes)
        m_table->setRowCount(0);
}

void UdsConfigDialog::importProfileJson()
{
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("导入虚拟 ECU Profile JSON"), QString(),
        QStringLiteral("Profile JSON (*.json);;所有文件 (*)"));
    if (path.isEmpty())
        return;

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, QStringLiteral("导入失败"),
                             QStringLiteral("无法打开文件：%1").arg(path));
        return;
    }
    QJsonParseError parseErr{};
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseErr);
    if (doc.isNull() || !doc.isObject()) {
        QMessageBox::warning(this, QStringLiteral("导入失败"),
                             QStringLiteral("JSON 解析失败：%1").arg(parseErr.errorString()));
        return;
    }

    const QJsonObject root = doc.object();
    const QJsonObject responses = root.value(QStringLiteral("udsResponses")).toObject();
    if (responses.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("导入 Profile"),
                                 QStringLiteral("该文件未包含 udsResponses 配置。"));
        return;
    }

    const QDir baseDir = QFileInfo(path).absoluteDir();
    int added = 0;
    int updated = 0;
    int failed = 0;

    for (auto it = responses.constBegin(); it != responses.constEnd(); ++it) {
        const QString keyNorm = keyHexDigits(it.key());
        if (keyNorm.isEmpty() || (keyNorm.size() % 2) != 0) {
            ++failed;
            continue;
        }
        const QByteArray request = QByteArray::fromHex(keyNorm.toLatin1());
        if (request.isEmpty()) {
            ++failed;
            continue;
        }

        const QJsonObject item = it.value().toObject();
        QByteArray payload;
        bool payloadOk = false;
        if (item.contains(QStringLiteral("dataFile"))) {
            const QString dataFileName = item.value(QStringLiteral("dataFile")).toString();
            const QString dataFilePath = baseDir.filePath(dataFileName);
            QFile dataFile(dataFilePath);
            if (dataFile.open(QIODevice::ReadOnly)) {
                payload = parseHexFlexible(QString::fromLatin1(dataFile.readAll()), &payloadOk);
            }
        } else {
            payload = parseHexFlexible(item.value(QStringLiteral("data")).toString(), &payloadOk);
        }
        if (!payloadOk || payload.isEmpty()) {
            ++failed;
            continue;
        }

        // 复刻原 VirtualChannel::buildSimulatedResponse 的配置响应展开规则：
        //   响应 = (SID | 0x40) + [22/2E 回显请求 RID 两字节] + data 净荷
        const quint8 sid = static_cast<quint8>(request.at(0));
        QByteArray response;
        response.append(static_cast<char>(sid | 0x40));
        if ((sid == 0x22 || sid == 0x2E) && request.size() >= 3) {
            response.append(request.at(1));
            response.append(request.at(2));
        }
        response.append(payload);

        if (appendOrUpdateRow(request, response))
            ++added;
        else
            ++updated;
    }
    m_table->resizeColumnToContents(0);

    QMessageBox::information(
        this, QStringLiteral("导入 Profile"),
        QStringLiteral("已导入 %1 条 UDS 响应（新增 %2，覆盖 %3，跳过无效 %4）")
            .arg(responses.size()).arg(added).arg(updated).arg(failed));
}

bool UdsConfigDialog::buildConfig(UdsConfig &out, QString *error) const
{
    auto setErr = [error](const QString &msg) {
        if (error)
            *error = msg;
    };

    bool ok = false;
    const QString reqText = m_reqIdEdit->text().trimmed();
    const uint reqId = reqText.toUInt(&ok, 0);
    if (!ok || reqId > 0x1FFFFFFFu) {
        setErr(QStringLiteral("UDS 请求 CAN ID 无效：%1").arg(reqText));
        return false;
    }
    ok = false;
    const QString resText = m_resIdEdit->text().trimmed();
    const uint resId = resText.toUInt(&ok, 0);
    if (!ok || resId > 0x1FFFFFFFu) {
        setErr(QStringLiteral("UDS 响应 CAN ID 无效：%1").arg(resText));
        return false;
    }

    out = UdsConfig();
    out.reqCanId = reqId;
    out.resCanId = resId;
    out.isFdMode = m_frameModeCombo->currentData().toBool();

    for (int r = 0; r < m_table->rowCount(); ++r) {
        const QTableWidgetItem *reqItem = m_table->item(r, 0);
        const QTableWidgetItem *resItem = m_table->item(r, 1);
        const QString reqTextRow = reqItem ? reqItem->text().trimmed() : QString();
        const QString resTextRow = resItem ? resItem->text().trimmed() : QString();
        if (reqTextRow.isEmpty() && resTextRow.isEmpty())
            continue;

        bool reqOk = false;
        bool resOk = false;
        const QByteArray req = parseHexFlexible(reqTextRow, &reqOk);
        const QByteArray res = parseHexFlexible(resTextRow, &resOk);
        if (!reqOk || req.isEmpty()) {
            setErr(QStringLiteral("第 %1 行请求报文不是有效的十六进制字节串").arg(r + 1));
            return false;
        }
        if (!resOk || res.isEmpty()) {
            setErr(QStringLiteral("第 %1 行响应报文不是有效的十六进制字节串").arg(r + 1));
            return false;
        }
        if (res.size() > 4095) {
            setErr(QStringLiteral("第 %1 行响应报文超过 ISO-TP 上限 4095 字节").arg(r + 1));
            return false;
        }
        out.entries.append(UdsEntry{ req, res });
    }
    return true;
}

UdsConfig UdsConfigDialog::config() const
{
    UdsConfig cfg;
    buildConfig(cfg, nullptr);
    return cfg;
}

void UdsConfigDialog::accept()
{
    UdsConfig cfg;
    QString err;
    if (!buildConfig(cfg, &err)) {
        QMessageBox::warning(this, QStringLiteral("UDS 响应配置"), err);
        return;
    }
    QDialog::accept();
}
