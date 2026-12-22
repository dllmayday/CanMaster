#include "DbcDecodeView.h"

#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSplitter>
#include <QTableView>
#include <QTableWidget>
#include <QVBoxLayout>

#include "app/BusSession.h"
#include "model/DbcTraceModel.h"
#include "model/SignalPack.h"
#include "model/TraceFilterProxy.h"
#include "dbc/DbcDatabase.h"

namespace {
constexpr int kFlushIntervalMs = 30;
constexpr int kMaxRowsPerFlush = 200;
constexpr qint64 kDetailIntervalMs = 60;
constexpr int kMaxPendingRows = 100000;
} // namespace

DbcDecodeView::DbcDecodeView(QWidget *parent) : QWidget(parent)
{
    m_model = new DbcTraceModel(this);
    m_proxy = new TraceFilterProxy(this);
    m_proxy->setSourceModel(m_model);

    buildUi();

    connect(&BusSession::instance(), &BusSession::framesLogged, this,
            [this](const QVector<TraceFrame> &frames, const QStringList &) { onFramesLogged(frames); });

    m_loop = uiLoop();
}

DbcDecodeView::~DbcDecodeView() = default;

void DbcDecodeView::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(4, 4, 4, 4);
    root->setSpacing(4);

    auto *tools = new QHBoxLayout();
    auto *loadBtn = new QPushButton(QStringLiteral("导入 DBC"), this);
    m_fileLabel = new QLabel(QStringLiteral("未加载 DBC"), this);
    m_fileLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    m_pauseBtn = new QPushButton(QStringLiteral("暂停"), this);
    m_clearBtn = new QPushButton(QStringLiteral("清空"), this);
    m_filterEdit = new QLineEdit(this);
    m_filterEdit->setPlaceholderText(QStringLiteral("按报文名 / 帧ID 过滤"));
    m_filterEdit->setClearButtonEnabled(true);
    m_countLabel = new QLabel(QStringLiteral("0 条"), this);

    tools->addWidget(loadBtn);
    tools->addWidget(m_fileLabel, 1);
    tools->addWidget(m_filterEdit);
    tools->addWidget(m_pauseBtn);
    tools->addWidget(m_clearBtn);
    tools->addWidget(m_countLabel);
    root->addLayout(tools);

    m_table = new QTableView(this);
    m_table->setModel(m_proxy);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setShowGrid(false);
    m_table->verticalHeader()->setVisible(false);
    m_table->verticalHeader()->setDefaultSectionSize(22);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_table->horizontalHeader()->setStretchLastSection(true);

    m_detail = new QTableWidget(0, 11, this);
    m_detail->setHorizontalHeaderLabels(
        { QStringLiteral("序号"), QStringLiteral("信号名"), QStringLiteral("物理值"),
          QStringLiteral("原始值(Hex)"), QStringLiteral("值描述"), QStringLiteral("单位"),
          QStringLiteral("变换比例"), QStringLiteral("变换偏移"), QStringLiteral("起始位"),
          QStringLiteral("位宽"), QStringLiteral("注释") });
    m_detail->horizontalHeader()->setStretchLastSection(true);
    m_detail->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_detail->verticalHeader()->setVisible(false);
    m_detail->verticalHeader()->setDefaultSectionSize(22);
    m_detail->setAlternatingRowColors(true);
    m_detail->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_detail->setSelectionBehavior(QAbstractItemView::SelectRows);

    applyDefaultColumnWidths();

    auto *splitter = new QSplitter(Qt::Vertical, this);
    splitter->addWidget(m_table);
    splitter->addWidget(m_detail);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    root->addWidget(splitter, 1);

    connect(loadBtn, &QPushButton::clicked, this, &DbcDecodeView::requestLoadDbc);
    connect(m_pauseBtn, &QPushButton::clicked, this, &DbcDecodeView::togglePaused);
    connect(m_clearBtn, &QPushButton::clicked, this, &DbcDecodeView::clearAll);
    connect(m_filterEdit, &QLineEdit::textChanged, this, [this](const QString &) { applyFilters(); });
    connect(m_table->selectionModel(), &QItemSelectionModel::selectionChanged, this,
            [this](const QItemSelection &, const QItemSelection &) {
                m_detailDirty = true;
                rebuildDetail();   // 点击是低频操作，直接刷新即可
            });
}

void DbcDecodeView::setDatabase(const as::dbc::DbcDatabase *database)
{
    m_model->setDatabase(database);
    m_pending.clear();
    m_detail->setRowCount(0);
    if (database && database->isLoaded()) {
        m_fileLabel->setText(QStringLiteral("%1（%2 条报文）")
                                 .arg(database->filePath())
                                 .arg(database->messages().size()));
        m_fileLabel->setToolTip(database->filePath());
    } else {
        m_fileLabel->setText(QStringLiteral("未加载 DBC"));
        m_fileLabel->setToolTip(QString());
    }
    m_countLabel->setText(QStringLiteral("0 条"));
}

void DbcDecodeView::applyFilters()
{
    QString text = m_filterEdit->text().trimmed();
    m_proxy->setColumnContains(DbcTraceModel::ColName, text);
    // ID 列按十进制/十六进制文本同时匹配：这里简单用包含，输入 0x 前缀时去前缀
    if (text.startsWith(QLatin1String("0x"), Qt::CaseInsensitive))
        text = text.mid(2).toUpper();
    m_proxy->setColumnContains(DbcTraceModel::ColId, text);
}

void DbcDecodeView::togglePaused()
{
    m_paused = !m_paused;
    m_pauseBtn->setText(m_paused ? QStringLiteral("继续") : QStringLiteral("暂停"));
}

void DbcDecodeView::applyDefaultColumnWidths()
{
    // 上表：最后一列（数据）由 stretchLastSection 铺满
    if (m_table) {
        static const struct
        {
            int column;
            int width;
        } kWidths[] = {
            {DbcTraceModel::ColSeq, 60},       {DbcTraceModel::ColTime, 110},
            {DbcTraceModel::ColName, 170},     {DbcTraceModel::ColId, 110},
            {DbcTraceModel::ColFrameType, 80}, {DbcTraceModel::ColDirection, 60},
            {DbcTraceModel::ColCount, 70},     {DbcTraceModel::ColLength, 56},
        };
        for (const auto &item : kWidths)
            m_table->setColumnWidth(item.column, item.width);
    }

    // 下表：信号详情，最后一列（注释）铺满
    if (m_detail) {
        static const struct
        {
            int column;
            int width;
        } kDetailWidths[] = {
            {0, 50},   {1, 170}, {2, 110}, {3, 110},
            {4, 120},  {5, 70},  {6, 90},  {7, 90},
            {8, 80},   {9, 70},
        };
        for (const auto &item : kDetailWidths)
            m_detail->setColumnWidth(item.column, item.width);
    }
}

void DbcDecodeView::clearAll()
{
    m_pending.clear();
    m_model->clearFrames();
    m_detail->setRowCount(0);
    m_countLabel->setText(QStringLiteral("0 条"));
}

void DbcDecodeView::onFramesLogged(const QVector<TraceFrame> &frames)
{
    if (frames.isEmpty())
        return;
    m_pending += frames;
    if (m_pending.size() > kMaxPendingRows)
        m_pending.remove(0, m_pending.size() - kMaxPendingRows / 2);
}

co::Task DbcDecodeView::uiLoop()
{
    while (true) {
        if (!co_await co::sleepFor(this, kFlushIntervalMs))
            co_return;

        if (!m_paused && !m_pending.isEmpty()) {
            const int batch = qMin<int>(m_pending.size(), kMaxRowsPerFlush);
            QVector<TraceFrame> chunk = m_pending.mid(0, batch);
            m_pending.remove(0, batch);

            m_model->appendFrames(chunk);
            m_countLabel->setText(QStringLiteral("%1 条").arg(m_model->rowCount()));
            m_detailDirty = true;
        }

        if (m_detailDirty) {
            const qint64 now = QDateTime::currentMSecsSinceEpoch();
            if (now - m_lastDetailRefresh >= kDetailIntervalMs) {
                m_lastDetailRefresh = now;
                m_detailDirty = false;
                rebuildDetail();
            }
        }
    }
}

void DbcDecodeView::rebuildDetail()
{
    const QModelIndex current = m_table->currentIndex();
    if (!current.isValid()) {
        m_detail->setRowCount(0);
        return;
    }
    const QModelIndex source = m_proxy->mapToSource(current);
    const int row = source.row();
    const as::dbc::Message *message = m_model->messageAt(row);
    const TraceFrame *frame = m_model->frameAt(row);
    if (!message || !frame) {
        m_detail->setRowCount(0);
        return;
    }

    const QVector<as::dbc::DecodedSignal> &decoded = m_model->signalsAt(row);
    m_detail->setRowCount(decoded.size());
    for (int i = 0; i < decoded.size(); ++i) {
        const as::dbc::DecodedSignal &value = decoded.at(i);
        const as::dbc::Signal *definition = message->findSignal(value.name);

        quint64 raw = 0;
        bool rawOk = false;
        if (definition)
            rawOk = sigpack::getBits(frame->data, *definition, &raw);

        const QStringList cells{
            QString::number(i),
            value.name,
            as::dbc::formatNumber(value.physical),
            rawOk ? QStringLiteral("0x%1").arg(raw, 0, 16).toUpper() : QStringLiteral("—"),
            value.valueText,
            value.unit,
            definition ? QString::number(definition->factor) : QString(),
            definition ? QString::number(definition->offset) : QString(),
            definition ? QString::number(definition->startBit) : QString(),
            definition ? QString::number(definition->length) : QString(),
            definition ? definition->comment : QString()
        };
        for (int c = 0; c < cells.size(); ++c) {
            auto *item = new QTableWidgetItem(cells.at(c));
            if (c != 1 && c != 4 && c != 5 && c != 10)
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            m_detail->setItem(i, c, item);
        }
        if (definition && !definition->unit.isEmpty())
            m_detail->item(i, 5)->setToolTip(definition->unit);
    }
}
