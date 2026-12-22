#include "DbcSendView.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>

#include "app/BusSession.h"
#include "model/SignalPack.h"
#include "dbc/DbcDatabase.h"

namespace {
enum QueueColumn {
    QueueName = 0,
    QueueId,
    QueueCanType,
    QueueRepeat,
    QueueInterval,
    QueueStatus,
    QueueSent,
    QueueLength,
    QueueData,
    QueueColumnCount
};

enum SignalColumn {
    SignalName = 0,
    SignalPhysical,
    SignalRaw,
    SignalValueText,
    SignalUnit,
    SignalFactor,
    SignalOffset,
    SignalStartBit,
    SignalLength,
    SignalComment,
    SignalColumnCount
};
} // namespace

DbcSendView::DbcSendView(QWidget *parent) : QWidget(parent)
{
    buildUi();
}

DbcSendView::~DbcSendView() = default;

void DbcSendView::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(4, 4, 4, 4);
    root->setSpacing(4);

    // ── 工具条 ──
    auto *tools = new QHBoxLayout();
    auto *loadBtn = new QPushButton(QStringLiteral("导入 DBC"), this);
    m_fileLabel = new QLabel(QStringLiteral("未加载 DBC"), this);
    m_fileLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_filterEdit = new QLineEdit(this);
    m_filterEdit->setPlaceholderText(QStringLiteral("过滤报文名 / ID"));
    m_filterEdit->setClearButtonEnabled(true);
    m_repeatSpin = new QSpinBox(this);
    m_repeatSpin->setRange(-1, 1000000);
    m_repeatSpin->setValue(-1);
    m_repeatSpin->setToolTip(QStringLiteral("-1 表示一直循环发送"));
    m_intervalSpin = new QSpinBox(this);
    m_intervalSpin->setRange(0, 600000);
    m_intervalSpin->setValue(100);
    m_intervalSpin->setSuffix(QStringLiteral(" ms"));
    m_sendBtn = new QPushButton(QStringLiteral("发送"), this);
    m_sendBtn->setProperty("accent", true);
    m_stopBtn = new QPushButton(QStringLiteral("停止"), this);
    m_stopBtn->setEnabled(false);

    tools->addWidget(loadBtn);
    tools->addWidget(m_fileLabel, 1);
    tools->addWidget(m_filterEdit);
    tools->addWidget(new QLabel(QStringLiteral("轮数:"), this));
    tools->addWidget(m_repeatSpin);
    tools->addWidget(new QLabel(QStringLiteral("间隔:"), this));
    tools->addWidget(m_intervalSpin);
    tools->addWidget(m_sendBtn);
    tools->addWidget(m_stopBtn);
    root->addLayout(tools);

    // ── 报文列表 / 发送队列 + 信号表 ──
    auto *splitter = new QSplitter(Qt::Horizontal, this);

    m_messageTable = new QTableWidget(0, 4, this);
    m_messageTable->setHorizontalHeaderLabels({ QStringLiteral("名称"), QStringLiteral("ID"),
                                                QStringLiteral("DLC"), QStringLiteral("注释") });
    m_messageTable->verticalHeader()->setVisible(false);
    m_messageTable->verticalHeader()->setDefaultSectionSize(22);
    m_messageTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_messageTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_messageTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_messageTable->setAlternatingRowColors(true);
    m_messageTable->horizontalHeader()->setStretchLastSection(true);
    splitter->addWidget(m_messageTable);

    auto *right = new QSplitter(Qt::Vertical, this);

    m_queueTable = new QTableWidget(0, QueueColumnCount, this);
    m_queueTable->setHorizontalHeaderLabels(
        { QStringLiteral("消息名"), QStringLiteral("帧ID(Hex)"), QStringLiteral("CAN类型"),
          QStringLiteral("次数"), QStringLiteral("间隔(ms)"), QStringLiteral("状态"),
          QStringLiteral("已发"), QStringLiteral("长度"), QStringLiteral("数据(Hex)") });
    m_queueTable->verticalHeader()->setVisible(false);
    m_queueTable->verticalHeader()->setDefaultSectionSize(24);
    m_queueTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_queueTable->setSelectionMode(QAbstractItemView::SingleSelection);
    m_queueTable->setAlternatingRowColors(true);
    m_queueTable->horizontalHeader()->setStretchLastSection(true);
    right->addWidget(m_queueTable);

    m_signalTable = new QTableWidget(0, SignalColumnCount, this);
    m_signalTable->setHorizontalHeaderLabels(
        { QStringLiteral("信号名"), QStringLiteral("物理值"), QStringLiteral("原始值(Hex)"),
          QStringLiteral("值描述"), QStringLiteral("单位"), QStringLiteral("变换比例"),
          QStringLiteral("变换偏移"), QStringLiteral("起始位"), QStringLiteral("位宽"),
          QStringLiteral("注释") });
    m_signalTable->verticalHeader()->setVisible(false);
    m_signalTable->verticalHeader()->setDefaultSectionSize(24);
    m_signalTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_signalTable->setAlternatingRowColors(true);
    m_signalTable->horizontalHeader()->setStretchLastSection(true);
    right->addWidget(m_signalTable);

    right->setStretchFactor(0, 2);
    right->setStretchFactor(1, 3);
    splitter->addWidget(right);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 3);
    root->addWidget(splitter, 1);

    auto *bottom = new QHBoxLayout();
    auto *addBtn = new QPushButton(QStringLiteral("加入发送列表"), this);
    auto *removeBtn = new QPushButton(QStringLiteral("移除选中项"), this);
    m_statusLabel = new QLabel(QStringLiteral("空闲"), this);
    bottom->addWidget(addBtn);
    bottom->addWidget(removeBtn);
    bottom->addStretch(1);
    bottom->addWidget(m_statusLabel);
    root->addLayout(bottom);

    connect(loadBtn, &QPushButton::clicked, this, &DbcSendView::requestLoadDbc);
    connect(m_filterEdit, &QLineEdit::textChanged, this, [this](const QString &) {
        refreshMessageList();
    });
    connect(addBtn, &QPushButton::clicked, this, &DbcSendView::addSelectedMessageToQueue);
    connect(removeBtn, &QPushButton::clicked, this, &DbcSendView::removeSelectedQueueRow);
    connect(m_messageTable, &QTableWidget::cellDoubleClicked, this,
            [this](int, int) { addSelectedMessageToQueue(); });
    connect(m_queueTable, &QTableWidget::currentCellChanged, this,
            [this](int currentRow, int, int, int) {
                m_currentQueueRow = currentRow;
                showSignals(currentRow);
            });
    connect(m_signalTable, &QTableWidget::itemChanged, this,
            [this](QTableWidgetItem *item) { onSignalItemChanged(item->row(), item->column()); });
    connect(m_sendBtn, &QPushButton::clicked, this, &DbcSendView::sendOnce);
    connect(m_stopBtn, &QPushButton::clicked, this, &DbcSendView::stopSend);

    // 双击"发送"启动循环：单击为单次，避免误触长循环
    m_sendBtn->setToolTip(QStringLiteral("单击：按轮数发送一轮；再次点击在发送中停止"));
}

void DbcSendView::setDatabase(const as::dbc::DbcDatabase *database)
{
    m_db = database;
    m_queue.clear();
    m_currentQueueRow = -1;
    rebuildQueueTable();
    m_signalTable->setRowCount(0);
    refreshMessageList();

    if (database && database->isLoaded()) {
        m_fileLabel->setText(QStringLiteral("%1（%2 条报文）")
                                 .arg(database->filePath())
                                 .arg(database->messages().size()));
        m_fileLabel->setToolTip(database->filePath());
    } else {
        m_fileLabel->setText(QStringLiteral("未加载 DBC"));
        m_fileLabel->setToolTip(QString());
    }
}

void DbcSendView::refreshMessageList()
{
    m_messageIndex.clear();
    m_messageTable->setRowCount(0);
    if (!m_db || !m_db->isLoaded())
        return;

    const QString filter = m_filterEdit->text().trimmed();
    for (const as::dbc::Message &message : m_db->messages()) {
        if (!filter.isEmpty()) {
            const bool hit = message.name.contains(filter, Qt::CaseInsensitive)
                             || message.idText().contains(filter, Qt::CaseInsensitive);
            if (!hit)
                continue;
        }
        m_messageIndex.append(&message);
        const int row = m_messageTable->rowCount();
        m_messageTable->insertRow(row);
        m_messageTable->setItem(row, 0, new QTableWidgetItem(message.name));
        m_messageTable->setItem(row, 1, new QTableWidgetItem(message.idText()));
        m_messageTable->setItem(row, 2, new QTableWidgetItem(QString::number(message.dlc)));
        m_messageTable->setItem(row, 3, new QTableWidgetItem(message.comment));
    }
    m_messageTable->resizeColumnsToContents();
}

void DbcSendView::addSelectedMessageToQueue()
{
    const int row = m_messageTable->currentRow();
    if (row < 0 || row >= m_messageIndex.size()) {
        emit logMessage(QStringLiteral("请先在左侧选择一条 DBC 报文"));
        return;
    }
    const as::dbc::Message *message = m_messageIndex.at(row);
    if (!message)
        return;

    DbcSendQueueItem item;
    item.name = message->name;
    item.id = message->id;
    item.extended = message->isExtended;
    item.fd = message->isFd;
    item.dlc = message->dlc > 0 ? message->dlc : 8;
    for (const as::dbc::Signal &signal : message->signalList)
        item.values.insert(signal.name, 0.0);
    item.payload = sigpack::buildPayload(*message, item.values);
    m_queue.append(item);

    rebuildQueueTable();
    const int newRow = m_queue.size() - 1;
    m_queueTable->setCurrentCell(newRow, QueueName);
}

void DbcSendView::removeSelectedQueueRow()
{
    const int row = m_queueTable->currentRow();
    if (row < 0 || row >= m_queue.size())
        return;
    m_queue.remove(row);
    m_currentQueueRow = -1;
    rebuildQueueTable();
    m_signalTable->setRowCount(0);
}

void DbcSendView::rebuildQueueTable()
{
    m_queueTable->setRowCount(0);
    for (int i = 0; i < m_queue.size(); ++i) {
        const DbcSendQueueItem &item = m_queue.at(i);
        m_queueTable->insertRow(i);
        m_queueTable->setItem(i, QueueName, new QTableWidgetItem(item.name));
        m_queueTable->setItem(i, QueueId, new QTableWidgetItem(QStringLiteral("0x%1")
                                                                  .arg(item.id, 0, 16)
                                                                  .toUpper()));
        m_queueTable->setItem(i, QueueCanType,
                              new QTableWidgetItem(item.fd ? "CAN FD" : "CAN"));
        m_queueTable->setItem(i, QueueRepeat, new QTableWidgetItem(QStringLiteral("1")));
        m_queueTable->setItem(i, QueueInterval, new QTableWidgetItem(QStringLiteral("100")));
        m_queueTable->setItem(i, QueueStatus, new QTableWidgetItem(QStringLiteral("无")));
        m_queueTable->setItem(i, QueueSent, new QTableWidgetItem(QStringLiteral("0")));
        m_queueTable->setItem(i, QueueLength,
                              new QTableWidgetItem(QString::number(item.payload.size())));
        m_queueTable->setItem(i, QueueData,
                              new QTableWidgetItem(
                                  QString::fromLatin1(item.payload.toHex(' ')).toUpper()));

        for (int c = 0; c < QueueColumnCount; ++c) {
            QTableWidgetItem *cell = m_queueTable->item(i, c);
            if (!cell)
                continue;
            const bool editable = (c == QueueRepeat || c == QueueInterval);
            cell->setFlags(editable ? (Qt::ItemIsEnabled | Qt::ItemIsEditable | Qt::ItemIsSelectable)
                                    : (Qt::ItemIsEnabled | Qt::ItemIsSelectable));
        }
    }
    m_queueTable->resizeColumnsToContents();
}

void DbcSendView::updateQueueRow(int index)
{
    if (index < 0 || index >= m_queue.size())
        return;
    const DbcSendQueueItem &item = m_queue.at(index);
    if (QTableWidgetItem *cell = m_queueTable->item(index, QueueLength))
        cell->setText(QString::number(item.payload.size()));
    if (QTableWidgetItem *cell = m_queueTable->item(index, QueueData))
        cell->setText(QString::fromLatin1(item.payload.toHex(' ')).toUpper());
}

void DbcSendView::showSignals(int queueRow)
{
    m_signalUpdating = true;
    m_signalTable->setRowCount(0);

    if (!m_db || queueRow < 0 || queueRow >= m_queue.size()) {
        m_signalUpdating = false;
        return;
    }
    const DbcSendQueueItem &item = m_queue.at(queueRow);
    const as::dbc::Message *message = m_db->messageById(item.id, item.extended);
    if (!message) {
        m_signalUpdating = false;
        return;
    }

    m_signalTable->setRowCount(message->signalList.size());
    for (int i = 0; i < message->signalList.size(); ++i) {
        const as::dbc::Signal &signal = message->signalList.at(i);
        const double physical = item.values.value(signal.name, 0.0);

        quint64 raw = 0;
        QByteArray temp = item.payload;
        if (sigpack::setPhysical(temp, signal, physical))
            sigpack::getBits(temp, signal, &raw);

        m_signalTable->setItem(i, SignalName, new QTableWidgetItem(signal.name));
        auto *physicalItem = new QTableWidgetItem(as::dbc::formatNumber(physical));
        physicalItem->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_signalTable->setItem(i, SignalPhysical, physicalItem);
        m_signalTable->setItem(i, SignalRaw,
                               new QTableWidgetItem(QStringLiteral("0x%1").arg(raw, 0, 16).toUpper()));
        m_signalTable->setItem(i, SignalValueText,
                               new QTableWidgetItem(signal.valueTextFor(qint64(raw))));
        m_signalTable->setItem(i, SignalUnit, new QTableWidgetItem(signal.unit));
        m_signalTable->setItem(i, SignalFactor, new QTableWidgetItem(QString::number(signal.factor)));
        m_signalTable->setItem(i, SignalOffset, new QTableWidgetItem(QString::number(signal.offset)));
        m_signalTable->setItem(i, SignalStartBit, new QTableWidgetItem(QString::number(signal.startBit)));
        m_signalTable->setItem(i, SignalLength, new QTableWidgetItem(QString::number(signal.length)));
        m_signalTable->setItem(i, SignalComment, new QTableWidgetItem(signal.comment));

        for (int c = 0; c < SignalColumnCount; ++c) {
            QTableWidgetItem *cell = m_signalTable->item(i, c);
            if (!cell)
                continue;
            if (c == SignalPhysical)
                cell->setFlags(Qt::ItemIsEnabled | Qt::ItemIsEditable | Qt::ItemIsSelectable);
            else
                cell->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
        }

        // 有值表的信号给出下拉选择，等价于 SavvyCAN 的值名编辑
        if (!signal.valueDescriptions.isEmpty()) {
            auto *combo = new QComboBox(m_signalTable);
            combo->addItem(QString(), QVariant());
            for (const as::dbc::ValueDescription &vd : signal.valueDescriptions)
                combo->addItem(vd.text, QVariant::fromValue<qlonglong>(vd.value));
            m_signalTable->setCellWidget(i, SignalValueText, combo);
            connect(combo, &QComboBox::currentIndexChanged, this, [this, combo, signal]() {
                const QVariant data = combo->currentData();
                if (!data.isValid())
                    return;
                const double raw = double(data.toLongLong());
                const double physical = sigpack::physicalFromRaw(signal, raw);
                for (int r = 0; r < m_signalTable->rowCount(); ++r) {
                    QTableWidgetItem *nameItem = m_signalTable->item(r, SignalName);
                    if (nameItem && nameItem->text() == signal.name) {
                        QTableWidgetItem *cell = m_signalTable->item(r, SignalPhysical);
                        if (cell)
                            cell->setText(as::dbc::formatNumber(physical));
                        break;
                    }
                }
            });
        }
    }
    m_signalTable->resizeColumnsToContents();
    m_signalUpdating = false;
}

void DbcSendView::onSignalItemChanged(int signalRow, int column)
{
    if (m_signalUpdating || column != SignalPhysical)
        return;
    if (m_currentQueueRow < 0 || m_currentQueueRow >= m_queue.size() || !m_db)
        return;

    QTableWidgetItem *nameItem = m_signalTable->item(signalRow, SignalName);
    QTableWidgetItem *valueItem = m_signalTable->item(signalRow, SignalPhysical);
    if (!nameItem || !valueItem)
        return;

    DbcSendQueueItem &item = m_queue[m_currentQueueRow];
    const as::dbc::Message *message = m_db->messageById(item.id, item.extended);
    if (!message)
        return;
    const as::dbc::Signal *signal = message->findSignal(nameItem->text());
    if (!signal)
        return;

    bool ok = false;
    const double physical = valueItem->text().toDouble(&ok);
    if (!ok) {
        valueItem->setText(as::dbc::formatNumber(item.values.value(signal->name, 0.0)));
        emit logMessage(QStringLiteral("信号 %1 的数值非法").arg(signal->name));
        return;
    }

    item.values.insert(signal->name, physical);
    item.payload = sigpack::buildPayload(*message, item.values);
    updateQueueRow(m_currentQueueRow);

    quint64 raw = 0;
    sigpack::getBits(item.payload, *signal, &raw);
    m_signalUpdating = true;
    if (QTableWidgetItem *rawItem = m_signalTable->item(signalRow, SignalRaw))
        rawItem->setText(QStringLiteral("0x%1").arg(raw, 0, 16).toUpper());
    if (auto *combo = qobject_cast<QComboBox *>(m_signalTable->cellWidget(signalRow, SignalValueText))) {
        const int index = combo->findData(QVariant::fromValue<qlonglong>(qint64(raw)));
        combo->setCurrentIndex(index >= 0 ? index : 0);
    }
    m_signalUpdating = false;
}

bool DbcSendView::sendQueueItem(int index, QString *error)
{
    if (index < 0 || index >= m_queue.size()) {
        if (error)
            *error = QStringLiteral("发送项不存在");
        return false;
    }
    const DbcSendQueueItem &item = m_queue.at(index);
    CanSendRequest request;
    request.id = item.id;
    request.extended = item.extended;
    request.fd = item.fd;
    request.dlc = item.payload.size();
    request.data = item.payload;
    return BusSession::instance().sendFrame(request, error);
}

void DbcSendView::sendOnce()
{
    if (m_running) {
        stopSend();
        return;
    }
    if (m_loopActive) {
        // 上一轮协程还没退出（仍挂在 sleep 上），覆盖 Task 会销毁运行中的帧
        emit logMessage(QStringLiteral("上一轮发送尚未退出，请稍候再试"));
        return;
    }
    if (m_queue.isEmpty()) {
        emit logMessage(QStringLiteral("发送列表为空：请先双击左侧报文加入"));
        return;
    }
    if (!BusSession::instance().isOpen()) {
        emit logMessage(QStringLiteral("总线未连接"));
        return;
    }

    m_running = true;
    m_sendBtn->setText(QStringLiteral("停止"));
    m_stopBtn->setEnabled(true);
    m_statusLabel->setText(QStringLiteral("发送中"));
    m_totalSent = 0;
    m_loop = sendLoop(m_intervalSpin->value());
}

void DbcSendView::stopSend()
{
    m_running = false;
    m_sendBtn->setText(QStringLiteral("发送"));
    m_stopBtn->setEnabled(false);
    m_statusLabel->setText(QStringLiteral("已停止"));
}

co::Task DbcSendView::sendLoop(int intervalMs)
{
    m_loopActive = true;
    const int rounds = m_repeatSpin->value();
    int done = 0;
    while (m_running && (rounds < 0 || done < rounds)) {
        for (int i = 0; i < m_queue.size() && m_running; ++i) {
            int repeat = 1;
            if (QTableWidgetItem *cell = m_queueTable->item(i, QueueRepeat))
                repeat = qMax(1, cell->text().toInt());
            int gap = intervalMs;
            if (QTableWidgetItem *cell = m_queueTable->item(i, QueueInterval)) {
                const int rowGap = cell->text().toInt();
                if (rowGap > 0)
                    gap = rowGap;
            }

            quint64 sent = 0;
            for (int n = 0; n < repeat && m_running; ++n) {
                QString error;
                const bool ok = sendQueueItem(i, &error);
                if (QTableWidgetItem *status = m_queueTable->item(i, QueueStatus))
                    status->setText(ok ? QStringLiteral("成功") : QStringLiteral("失败"));
                if (!ok) {
                    emit logMessage(QStringLiteral("DBC 发送失败：%1").arg(error));
                    break;
                }
                ++sent;
                ++m_totalSent;
                if (QTableWidgetItem *sentItem = m_queueTable->item(i, QueueSent))
                    sentItem->setText(QString::number(sent));
                if (!co_await co::sleepFor(this, qMax(1, gap)))
                    co_return;
            }
        }
        ++done;
        m_statusLabel->setText(QStringLiteral("已完成 %1 轮，共 %2 帧").arg(done).arg(m_totalSent));
        if (!m_running)
            break;
        if (rounds > 0 && done >= rounds)
            break;
        if (!co_await co::sleepFor(this, qMax(1, m_intervalSpin->value())))
            co_return;
    }
    m_running = false;
    m_loopActive = false;
    m_sendBtn->setText(QStringLiteral("发送"));
    m_stopBtn->setEnabled(false);
    m_statusLabel->setText(QStringLiteral("空闲，共发送 %1 帧").arg(m_totalSent));
}
