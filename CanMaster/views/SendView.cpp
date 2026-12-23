#include "SendView.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <limits>

namespace {
enum RowColumn {
    RowEnabled = 0,
    RowIndex,
    RowStatus,
    RowId,
    RowProtocol,
    RowLength,
    RowName,
    RowData,
    RowFrameType,
    RowFrameFormat,
    RowInterval,
    RowColumnCount
};

constexpr int kMaxRepeat = 1000000;

QString hexText(const QByteArray &data)
{
    return QString::fromLatin1(data.toHex(' ')).toUpper();
}

QByteArray parseHex(const QString &text)
{
    QString cleaned;
    cleaned.reserve(text.size());
    for (const QChar ch : text) {
        if (ch.isSpace() || ch == QLatin1Char(','))
            continue;
        cleaned.append(ch);
    }
    return QByteArray::fromHex(cleaned.toLatin1());
}
} // namespace

SendView::SendView(QWidget *parent) : QWidget(parent)
{
    buildUi();
}

SendView::~SendView() = default;

void SendView::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(4, 4, 4, 4);
    root->setSpacing(6);

    // ── 帧发送 ──
    auto *form = new QGroupBox(QStringLiteral("帧发送"), this);
    auto *grid = new QGridLayout(form);
    grid->setHorizontalSpacing(8);

    m_channelCombo = new QComboBox(form);
    m_channelCombo->setEditable(false);
    m_channelCombo->setToolTip(QStringLiteral("当前连接的虚拟总线通道"));

    m_frameTypeCombo = new QComboBox(form);
    m_frameTypeCombo->addItem(QStringLiteral("标准帧"), false);
    m_frameTypeCombo->addItem(QStringLiteral("扩展帧"), true);

    m_canTypeCombo = new QComboBox(form);
    m_canTypeCombo->addItem(QStringLiteral("CAN"), false);
    m_canTypeCombo->addItem(QStringLiteral("CAN FD"), true);

    m_frameFormatCombo = new QComboBox(form);
    m_frameFormatCombo->addItem(QStringLiteral("数据帧"), false);
    m_frameFormatCombo->addItem(QStringLiteral("远程帧"), true);

    m_idEdit = new QLineEdit(QStringLiteral("0x123"), form);
    m_dlcSpin = new QSpinBox(form);
    m_dlcSpin->setRange(0, 64);
    m_dlcSpin->setValue(8);
    m_dataEdit = new QLineEdit(QStringLiteral("00 11 22 33 44 55 66 77"), form);
    m_repeatSpin = new QSpinBox(form);
    m_repeatSpin->setRange(-1, kMaxRepeat);
    m_repeatSpin->setValue(1);
    m_repeatSpin->setToolTip(QStringLiteral("-1 表示一直发送"));
    m_intervalSpin = new QSpinBox(form);
    m_intervalSpin->setRange(0, 600000);
    m_intervalSpin->setValue(50);
    m_intervalSpin->setSuffix(QStringLiteral(" ms"));
    m_nameEdit = new QLineEdit(form);

    grid->addWidget(new QLabel(QStringLiteral("通道:"), form), 0, 0);
    grid->addWidget(m_channelCombo, 0, 1, 1, 3);
    grid->addWidget(new QLabel(QStringLiteral("帧类型:"), form), 0, 4);
    grid->addWidget(m_frameTypeCombo, 0, 5);
    grid->addWidget(new QLabel(QStringLiteral("CAN类型:"), form), 0, 6);
    grid->addWidget(m_canTypeCombo, 0, 7);

    grid->addWidget(new QLabel(QStringLiteral("帧ID(0x):"), form), 1, 0);
    grid->addWidget(m_idEdit, 1, 1);
    grid->addWidget(new QLabel(QStringLiteral("数据长度:"), form), 1, 4);
    grid->addWidget(m_dlcSpin, 1, 5);
    grid->addWidget(new QLabel(QStringLiteral("帧格式:"), form), 1, 6);
    grid->addWidget(m_frameFormatCombo, 1, 7);

    grid->addWidget(new QLabel(QStringLiteral("数据:"), form), 2, 0);
    grid->addWidget(m_dataEdit, 2, 1, 1, 7);

    grid->addWidget(new QLabel(QStringLiteral("发送次数:"), form), 3, 0);
    grid->addWidget(m_repeatSpin, 3, 1);
    grid->addWidget(new QLabel(QStringLiteral("每次间隔:"), form), 3, 4);
    grid->addWidget(m_intervalSpin, 3, 5);
    grid->addWidget(new QLabel(QStringLiteral("名称(可选):"), form), 3, 6);
    grid->addWidget(m_nameEdit, 3, 7);

    auto *formButtons = new QHBoxLayout();
    auto *addBtn = new QPushButton(QStringLiteral("添加到列表"), form);
    m_sendNowBtn = new QPushButton(QStringLiteral("立即发送"), form);
    m_sendNowBtn->setProperty("accent", true);
    formButtons->addStretch(1);
    formButtons->addWidget(addBtn);
    formButtons->addWidget(m_sendNowBtn);
    grid->addLayout(formButtons, 4, 0, 1, 8);

    root->addWidget(form);

    // ── 列表发送 ──
    auto *listBox = new QGroupBox(QStringLiteral("列表发送"), this);
    auto *listLayout = new QVBoxLayout(listBox);

    m_rows = new QTableWidget(0, RowColumnCount, listBox);
    m_rows->setHorizontalHeaderLabels(
        { QString(), QStringLiteral("序号"), QStringLiteral("状态"), QStringLiteral("ID(0x)"),
          QStringLiteral("协议"), QStringLiteral("长度"), QStringLiteral("名称"),
          QStringLiteral("数据"), QStringLiteral("帧类型"), QStringLiteral("帧格式"),
          QStringLiteral("每次间隔(ms)") });
    m_rows->horizontalHeader()->setSectionResizeMode(RowEnabled, QHeaderView::Fixed);
    m_rows->setColumnWidth(RowEnabled, 28);
    m_rows->setColumnWidth(RowIndex, 46);
    m_rows->verticalHeader()->setVisible(false);
    m_rows->verticalHeader()->setDefaultSectionSize(24);
    m_rows->horizontalHeader()->setStretchLastSection(true);
    m_rows->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_rows->setAlternatingRowColors(true);
    listLayout->addWidget(m_rows, 1);

    auto *bottom = new QHBoxLayout();
    auto *selectAllBtn = new QPushButton(QStringLiteral("全选"), listBox);
    auto *invertBtn = new QPushButton(QStringLiteral("反选"), listBox);
    auto *upBtn = new QPushButton(QStringLiteral("上移"), listBox);
    auto *downBtn = new QPushButton(QStringLiteral("下移"), listBox);
    auto *removeBtn = new QPushButton(QStringLiteral("删除"), listBox);
    auto *clearBtn = new QPushButton(QStringLiteral("清空"), listBox);
    auto *importBtn = new QPushButton(QStringLiteral("导入"), listBox);
    auto *exportBtn = new QPushButton(QStringLiteral("导出"), listBox);

    bottom->addWidget(selectAllBtn);
    bottom->addWidget(invertBtn);
    bottom->addWidget(upBtn);
    bottom->addWidget(downBtn);
    bottom->addWidget(removeBtn);
    bottom->addWidget(clearBtn);
    bottom->addWidget(importBtn);
    bottom->addWidget(exportBtn);
    bottom->addStretch(1);
    m_startListBtn = new QPushButton(QStringLiteral("启动列表发送"), listBox);
    m_startListBtn->setProperty("accent", true);
    m_stopListBtn = new QPushButton(QStringLiteral("停止"), listBox);
    m_stopListBtn->setEnabled(false);
    bottom->addWidget(m_startListBtn);
    bottom->addWidget(m_stopListBtn);
    m_listStatusLabel = new QLabel(QStringLiteral("空闲"), listBox);
    bottom->addWidget(m_listStatusLabel);
    listLayout->addLayout(bottom);

    root->addWidget(listBox, 1);

    connect(addBtn, &QPushButton::clicked, this, &SendView::addFormToModel);
    connect(m_sendNowBtn, &QPushButton::clicked, this, &SendView::startImmediateSend);
    connect(selectAllBtn, &QPushButton::clicked, this, [this]() { selectAllRows(true); });
    connect(invertBtn, &QPushButton::clicked, this, [this]() {
        for (int r = 0; r < m_rows->rowCount(); ++r) {
            if (QTableWidgetItem *item = m_rows->item(r, RowEnabled))
                item->setCheckState(item->checkState() == Qt::Checked ? Qt::Unchecked : Qt::Checked);
        }
    });
    connect(upBtn, &QPushButton::clicked, this, [this]() { moveSelectedRow(-1); });
    connect(downBtn, &QPushButton::clicked, this, [this]() { moveSelectedRow(1); });
    connect(removeBtn, &QPushButton::clicked, this, &SendView::removeSelectedRows);
    connect(clearBtn, &QPushButton::clicked, this, &SendView::clearRows);
    connect(importBtn, &QPushButton::clicked, this, &SendView::importRows);
    connect(exportBtn, &QPushButton::clicked, this, &SendView::exportRows);
    connect(m_startListBtn, &QPushButton::clicked, this, &SendView::startListSend);
    connect(m_stopListBtn, &QPushButton::clicked, this, &SendView::stopSending);

    connect(&BusSession::instance(), &BusSession::connectionChanged, this,
            [this](bool open, const QString &name) {
                m_channelCombo->clear();
                m_channelCombo->addItem(open ? name : QStringLiteral("未连接"));
            });
    m_channelCombo->addItem(QStringLiteral("未连接"));
}

bool SendView::buildRequestFromForm(CanSendRequest *request, QString *error) const
{
    bool ok = false;
    const quint32 id = m_idEdit->text().trimmed().toUInt(&ok, 0);
    if (!ok) {
        if (error)
            *error = QStringLiteral("帧ID 格式错误（支持 0x 前缀）");
        return false;
    }
    request->id = id;
    request->extended = m_frameTypeCombo->currentData().toBool();
    request->fd = m_canTypeCombo->currentData().toBool();
    request->remote = m_frameFormatCombo->currentData().toBool();
    request->dlc = m_dlcSpin->value();
    request->data = request->remote ? QByteArray() : parseHex(m_dataEdit->text());
    if (request->data.size() > 64) {
        if (error)
            *error = QStringLiteral("数据超过 64 字节");
        return false;
    }
    if (request->data.size() != m_dlcSpin->value() && !request->remote)
        request->dlc = request->data.size();
    return true;
}

bool SendView::sendOnce(const CanSendRequest &request)
{
    QString error;
    if (!BusSession::instance().sendFrame(request, &error)) {
        emit logMessage(QStringLiteral("发送失败：%1").arg(error));
        return false;
    }
    return true;
}

void SendView::addFormToModel()
{
    CanSendRequest request;
    QString error;
    if (!buildRequestFromForm(&request, &error)) {
        QMessageBox::warning(this, QStringLiteral("参数错误"), error);
        return;
    }

    const int row = m_rows->rowCount();
    m_rows->insertRow(row);

    auto *check = new QTableWidgetItem();
    check->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
    check->setCheckState(Qt::Checked);
    m_rows->setItem(row, RowEnabled, check);

    m_rows->setItem(row, RowIndex, new QTableWidgetItem(QString::number(row)));
    m_rows->setItem(row, RowStatus, new QTableWidgetItem(QStringLiteral("无")));
    m_rows->setItem(row, RowId,
                    new QTableWidgetItem(QStringLiteral("%1").arg(request.id, 0, 16).toUpper()));
    m_rows->setItem(row, RowProtocol, new QTableWidgetItem(request.fd ? "CAN FD" : "CAN"));
    m_rows->setItem(row, RowLength, new QTableWidgetItem(QString::number(request.data.size())));
    m_rows->setItem(row, RowName, new QTableWidgetItem(m_nameEdit->text()));
    m_rows->setItem(row, RowData, new QTableWidgetItem(hexText(request.data)));
    m_rows->setItem(row, RowFrameType,
                    new QTableWidgetItem(request.extended ? QStringLiteral("扩展帧")
                                                          : QStringLiteral("标准帧")));
    m_rows->setItem(row, RowFrameFormat,
                    new QTableWidgetItem(request.remote ? QStringLiteral("远程帧")
                                                        : QStringLiteral("数据帧")));
    auto *interval = new QTableWidgetItem(QString::number(m_intervalSpin->value()));
    interval->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
    m_rows->setItem(row, RowInterval, interval);

    for (int c = 0; c < RowColumnCount; ++c) {
        if (c == RowEnabled || c == RowStatus)
            continue;
        if (QTableWidgetItem *item = m_rows->item(row, c))
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);
    }
}

void SendView::removeSelectedRows()
{
    const QModelIndexList selected = m_rows->selectionModel()->selectedRows();
    QList<int> rows;
    for (const QModelIndex &index : selected)
        rows.append(index.row());
    std::sort(rows.begin(), rows.end(), std::greater<int>());
    for (int row : rows)
        m_rows->removeRow(row);
    refreshRowNumbers();
}

void SendView::moveSelectedRow(int delta)
{
    const int row = m_rows->currentRow();
    if (row < 0)
        return;
    const int target = row + delta;
    if (target < 0 || target >= m_rows->rowCount())
        return;

    for (int c = 0; c < RowColumnCount; ++c) {
        QTableWidgetItem *a = m_rows->takeItem(row, c);
        QTableWidgetItem *b = m_rows->takeItem(target, c);
        m_rows->setItem(row, c, b);
        m_rows->setItem(target, c, a);
    }
    m_rows->setCurrentCell(target, 0);
    refreshRowNumbers();
}

void SendView::selectAllRows(bool selected)
{
    for (int r = 0; r < m_rows->rowCount(); ++r) {
        if (QTableWidgetItem *item = m_rows->item(r, RowEnabled))
            item->setCheckState(selected ? Qt::Checked : Qt::Unchecked);
    }
}

void SendView::clearRows()
{
    m_rows->setRowCount(0);
}

void SendView::importRows()
{
    const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("导入发送列表"), QString(),
                                                      QStringLiteral("发送列表 (*.csv *.txt)"));
    if (path.isEmpty())
        return;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("导入失败"), file.errorString());
        return;
    }
    QTextStream in(&file);
    int imported = 0;
    while (!in.atEnd()) {
        const QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        const QStringList parts = line.split(QLatin1Char(';'));
        if (parts.size() < 6)
            continue;
        // 名称;ID;协议(CAN/CAN FD);帧类型(0/1 扩展);帧格式(0/1 远程);间隔;数据HEX
        CanSendRequest request;
        bool ok = false;
        request.id = parts.at(1).trimmed().toUInt(&ok, 0);
        if (!ok)
            continue;
        request.fd = parts.at(2).trimmed().compare(QStringLiteral("CAN FD"), Qt::CaseInsensitive) == 0;
        request.extended = parts.at(3).trimmed() == QLatin1String("1");
        request.remote = parts.at(4).trimmed() == QLatin1String("1");
        const int intervalMs = parts.at(5).trimmed().toInt();
        if (parts.size() > 6)
            request.data = parseHex(parts.at(6));
        request.dlc = request.data.size();

        const int row = m_rows->rowCount();
        m_rows->insertRow(row);
        auto *check = new QTableWidgetItem();
        check->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
        check->setCheckState(Qt::Checked);
        m_rows->setItem(row, RowEnabled, check);
        m_rows->setItem(row, RowIndex, new QTableWidgetItem(QString::number(row)));
        m_rows->setItem(row, RowStatus, new QTableWidgetItem(QStringLiteral("无")));
        m_rows->setItem(row, RowId,
                        new QTableWidgetItem(QStringLiteral("%1").arg(request.id, 0, 16).toUpper()));
        m_rows->setItem(row, RowProtocol, new QTableWidgetItem(request.fd ? "CAN FD" : "CAN"));
        m_rows->setItem(row, RowLength, new QTableWidgetItem(QString::number(request.data.size())));
        m_rows->setItem(row, RowName, new QTableWidgetItem(parts.value(0)));
        m_rows->setItem(row, RowData, new QTableWidgetItem(hexText(request.data)));
        m_rows->setItem(row, RowFrameType,
                        new QTableWidgetItem(request.extended ? QStringLiteral("扩展帧")
                                                              : QStringLiteral("标准帧")));
        m_rows->setItem(row, RowFrameFormat,
                        new QTableWidgetItem(request.remote ? QStringLiteral("远程帧")
                                                            : QStringLiteral("数据帧")));
        m_rows->setItem(row, RowInterval, new QTableWidgetItem(QString::number(intervalMs)));
        ++imported;
    }
    emit logMessage(QStringLiteral("已导入发送列表 %1 条").arg(imported));
}

void SendView::exportRows()
{
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("导出发送列表"),
                                                      QStringLiteral("send_list.csv"),
                                                      QStringLiteral("发送列表 (*.csv *.txt)"));
    if (path.isEmpty())
        return;
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QMessageBox::warning(this, QStringLiteral("导出失败"), file.errorString());
        return;
    }
    QTextStream out(&file);
    out << "# 名称;ID;协议;帧类型(1=扩展);帧格式(1=远程);间隔ms;数据HEX\n";
    for (int r = 0; r < m_rows->rowCount(); ++r) {
        const auto text = [this, r](int column) {
            QTableWidgetItem *item = m_rows->item(r, column);
            return item ? item->text() : QString();
        };
        out << text(RowName) << ';' << text(RowId) << ';' << text(RowProtocol) << ';'
            << (text(RowFrameType) == QStringLiteral("扩展帧") ? '1' : '0') << ';'
            << (text(RowFrameFormat) == QStringLiteral("远程帧") ? '1' : '0') << ';'
            << text(RowInterval) << ';' << text(RowData) << '\n';
    }
}

bool SendView::buildRequestFromRow(int row, CanSendRequest *request, QString *error) const
{
    const auto text = [this, row](int column) {
        QTableWidgetItem *item = m_rows->item(row, column);
        return item ? item->text().trimmed() : QString();
    };
    bool ok = false;
    request->id = text(RowId).toUInt(&ok, 16);
    if (!ok) {
        if (error)
            *error = QStringLiteral("第 %1 行 ID 非法").arg(row + 1);
        return false;
    }
    request->fd = text(RowProtocol).compare(QStringLiteral("CAN FD"), Qt::CaseInsensitive) == 0;
    request->extended = text(RowFrameType) == QStringLiteral("扩展帧");
    request->remote = text(RowFrameFormat) == QStringLiteral("远程帧");
    request->data = request->remote ? QByteArray() : parseHex(text(RowData));
    request->dlc = request->data.size();
    return true;
}

void SendView::setRowStatus(int row, const QString &status)
{
    if (QTableWidgetItem *item = m_rows->item(row, RowStatus))
        item->setText(status);
}

void SendView::refreshRowNumbers()
{
    for (int r = 0; r < m_rows->rowCount(); ++r) {
        if (QTableWidgetItem *item = m_rows->item(r, RowIndex))
            item->setText(QString::number(r));
    }
}

void SendView::startImmediateSend()
{
    if (m_formRunning) {
        m_formRunning = false;   // 再次点击视为停止
        emit logMessage(QStringLiteral("已停止连续发送"));
        return;
    }
    if (m_formActive) {
        // 上一轮协程还挂在 sleep 上，此时覆盖 Task 会销毁正在运行的帧
        emit logMessage(QStringLiteral("上一轮发送尚未退出，请稍候再试"));
        return;
    }
    CanSendRequest request;
    QString error;
    if (!buildRequestFromForm(&request, &error)) {
        QMessageBox::warning(this, QStringLiteral("参数错误"), error);
        return;
    }
    m_formRunning = true;
    m_sendNowBtn->setText(QStringLiteral("停止发送"));
    m_formLoop = immediateLoop(m_repeatSpin->value(), m_intervalSpin->value());
}

co::Task SendView::immediateLoop(int repeat, int intervalMs)
{
    m_formActive = true;
    const quint64 total = repeat < 0 ? std::numeric_limits<quint64>::max() : quint64(repeat);
    quint64 sent = 0;
    while (m_formRunning && sent < total) {
        CanSendRequest request;
        QString error;
        if (!buildRequestFromForm(&request, &error)) {
            emit logMessage(error);
            break;
        }
        if (!sendOnce(request))
            break;
        ++sent;

        if (!co_await co::sleepFor(this, qMax(1, intervalMs)))
            co_return;
    }
    m_formRunning = false;
    m_formActive = false;
    m_sendNowBtn->setText(QStringLiteral("立即发送"));
    emit logMessage(QStringLiteral("单帧发送结束：共 %1 帧").arg(sent));
}

void SendView::startListSend()
{
    if (m_listRunning)
        return;
    if (m_listActive) {
        emit logMessage(QStringLiteral("上一轮列表发送尚未退出，请稍候再试"));
        return;
    }
    if (m_rows->rowCount() == 0) {
        emit logMessage(QStringLiteral("发送列表为空"));
        return;
    }
    // 清掉上一轮遗留的到期时间戳，让本轮所有勾选项立即发出第一帧
    for (int r = 0; r < m_rows->rowCount(); ++r) {
        if (QTableWidgetItem *item = m_rows->item(r, RowInterval))
            item->setData(Qt::UserRole, QVariant());
    }
    m_listRunning = true;
    m_startListBtn->setEnabled(false);
    m_stopListBtn->setEnabled(true);
    m_listStatusLabel->setText(QStringLiteral("发送中"));
    m_listLoop = listLoop();
}

void SendView::stopSending()
{
    m_listRunning = false;
    m_formRunning = false;
    m_listStatusLabel->setText(QStringLiteral("已停止"));
}

/*!
 * 列表发送：每行按自己的间隔独立定时，互不累加。
 *
 * 每行的下一次到期时刻记录在 RowInterval 单元格的 Qt::UserRole 里
 * （相对本轮 QElapsedTimer 起点的毫秒数）：主循环只比较"现在"和各行的 due，
 * 把到期的行各发一遍，然后睡到最近的一个到期点。
 *  - 各行真实周期 = 自己填的间隔，不会因为列表里还有别的报文而被拉长；
 *  - due 存在单元格上，行被上移/下移时随单元格一起移动，行被删除即随之消失；
 *  - 若某行落后超过一个周期（例如界面被卡住），从当前时刻重新计时，不补发。
 */
co::Task SendView::listLoop()
{
    m_listActive = true;
    QElapsedTimer clock;
    clock.start();
    quint64 sentTotal = 0;

    while (m_listRunning) {
        const qint64 now = clock.elapsed();
        qint64 nextWake = -1;
        bool hasRow = false;
        bool sentAny = false;

        for (int row = 0; row < m_rows->rowCount() && m_listRunning; ++row) {
            QTableWidgetItem *check = m_rows->item(row, RowEnabled);
            if (!check || check->checkState() != Qt::Checked)
                continue;
            hasRow = true;

            QTableWidgetItem *intervalItem = m_rows->item(row, RowInterval);
            const int intervalMs = qMax(1, intervalItem ? intervalItem->text().trimmed().toInt() : 0);
            const QVariant stored = intervalItem ? intervalItem->data(Qt::UserRole) : QVariant();
            qint64 due = stored.isValid() ? stored.toLongLong() : now;

            if (due <= now) {
                CanSendRequest request;
                QString error;
                if (!buildRequestFromRow(row, &request, &error)) {
                    setRowStatus(row, QStringLiteral("参数错误"));
                } else {
                    const bool ok = sendOnce(request);
                    setRowStatus(row, ok ? QStringLiteral("成功") : QStringLiteral("失败"));
                    ++sentTotal;
                    sentAny = true;
                }
                due = due + intervalMs;
                if (due <= now)
                    due = now + intervalMs;
                if (intervalItem)
                    intervalItem->setData(Qt::UserRole, due);
            }
            if (nextWake < 0 || due < nextWake)
                nextWake = due;
        }

        if (!hasRow) {
            emit logMessage(QStringLiteral("没有勾选任何发送项，列表发送结束"));
            break;
        }
        if (sentAny)
            m_listStatusLabel->setText(QStringLiteral("已发送 %1 帧").arg(sentTotal));

        const int waitMs = int(qBound<qint64>(qint64(1), nextWake - now, qint64(600000)));
        if (!co_await co::sleepFor(this, waitMs))
            co_return;
    }
    m_listRunning = false;
    m_listActive = false;
    m_startListBtn->setEnabled(true);
    m_stopListBtn->setEnabled(false);
    m_listStatusLabel->setText(QStringLiteral("空闲"));
}
