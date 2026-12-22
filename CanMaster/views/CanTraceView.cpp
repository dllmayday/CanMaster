#include "CanTraceView.h"

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QTableView>
#include <QVBoxLayout>

#include "app/BusSession.h"
#include "model/TraceFilterProxy.h"
#include "model/TraceModel.h"

namespace {
constexpr int kFlushIntervalMs = 30;   ///< 协程轮询间隔
constexpr int kMaxRowsPerFlush = 200;  ///< 每次入表行数上限（单次 insertRows 成本可控）
constexpr int kMaxPendingRows = 9999;
} // namespace

CanTraceView::CanTraceView(QWidget *parent) : QWidget(parent)
{
    buildUi();

    m_model = new TraceModel(this);
    m_proxy = new TraceFilterProxy(this);
    m_proxy->setSourceModel(m_model);
    m_table->setModel(m_proxy);

    connect(&BusSession::instance(), &BusSession::framesLogged, this,
            [this](const QVector<TraceFrame> &frames, const QStringList &) { onFramesLogged(frames); });

    m_loop = flushLoop();
}

CanTraceView::~CanTraceView() = default;

void CanTraceView::buildUi()
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(4, 4, 4, 4);
    root->setSpacing(4);

    // ── 工具条：暂停 / 清空 / 自动滚动 / 行数上限 ──
    auto *tools = new QHBoxLayout();
    m_pauseBtn = new QPushButton(QStringLiteral("暂停"), this);
    m_clearBtn = new QPushButton(QStringLiteral("清空"), this);
    m_autoScroll = new QCheckBox(QStringLiteral("自动滚动"), this);
    m_autoScroll->setChecked(true);
    m_limitSpin = new QSpinBox(this);
    m_limitSpin->setRange(1000, 1000000);
    m_limitSpin->setSingleStep(10000);
    m_limitSpin->setValue(9999);
    m_limitSpin->setSuffix(QStringLiteral(" 行"));
    m_countLabel = new QLabel(QStringLiteral("0 帧"), this);

    tools->addWidget(m_pauseBtn);
    tools->addWidget(m_clearBtn);
    tools->addWidget(m_autoScroll);
    tools->addSpacing(12);
    tools->addWidget(new QLabel(QStringLiteral("最大行数"), this));
    tools->addWidget(m_limitSpin);
    tools->addStretch(1);
    tools->addWidget(m_countLabel);
    root->addLayout(tools);

    // ── 过滤行：与主流工具的"表头过滤"一致，按列收窄 ──
    auto *filters = new QHBoxLayout();
    m_frameTypeFilter = new QComboBox(this);
    m_frameTypeFilter->addItem(QStringLiteral("帧类型: 全部"), QString());
    m_frameTypeFilter->addItem(QStringLiteral("标准帧"), QStringLiteral("标准帧"));
    m_frameTypeFilter->addItem(QStringLiteral("扩展帧"), QStringLiteral("扩展帧"));
    m_canTypeFilter = new QComboBox(this);
    m_canTypeFilter->addItem(QStringLiteral("CAN类型: 全部"), QString());
    m_canTypeFilter->addItem(QStringLiteral("CAN"), QStringLiteral("CAN"));
    m_canTypeFilter->addItem(QStringLiteral("CAN FD"), QStringLiteral("CAN FD"));
    m_dirFilter = new QComboBox(this);
    m_dirFilter->addItem(QStringLiteral("方向: 全部"), QString());
    m_dirFilter->addItem(QStringLiteral("Rx"), QStringLiteral("Rx"));
    m_dirFilter->addItem(QStringLiteral("Tx"), QStringLiteral("Tx"));
    m_idFilter = new QLineEdit(this);
    m_idFilter->setPlaceholderText(QStringLiteral("帧ID 过滤（支持 0x123 / 123）"));
    m_idFilter->setClearButtonEnabled(true);
    m_dataFilter = new QLineEdit(this);
    m_dataFilter->setPlaceholderText(QStringLiteral("数据 过滤（如 01 02）"));
    m_dataFilter->setClearButtonEnabled(true);

    filters->addWidget(m_frameTypeFilter);
    filters->addWidget(m_canTypeFilter);
    filters->addWidget(m_dirFilter);
    filters->addWidget(m_idFilter, 1);
    filters->addWidget(m_dataFilter, 1);
    root->addLayout(filters);

    m_table = new QTableView(this);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->setWordWrap(false);
    m_table->setShowGrid(false);
    m_table->verticalHeader()->setVisible(false);
    m_table->verticalHeader()->setDefaultSectionSize(22);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setHighlightSections(false);
    applyDefaultColumnWidths();
    root->addWidget(m_table, 1);

    connect(m_pauseBtn, &QPushButton::clicked, this, &CanTraceView::togglePaused);
    connect(m_clearBtn, &QPushButton::clicked, this, &CanTraceView::clearAll);
    connect(m_limitSpin, &QSpinBox::valueChanged, this,
            [this](int value) { m_model->setMaxRows(value); });
    connect(m_frameTypeFilter, &QComboBox::currentIndexChanged, this,
            [this](int) { applyFilters(); });
    connect(m_canTypeFilter, &QComboBox::currentIndexChanged, this,
            [this](int) { applyFilters(); });
    connect(m_dirFilter, &QComboBox::currentIndexChanged, this, [this](int) { applyFilters(); });
    connect(m_idFilter, &QLineEdit::textChanged, this, [this](const QString &) { applyFilters(); });
    connect(m_dataFilter, &QLineEdit::textChanged, this, [this](const QString &) { applyFilters(); });
}

void CanTraceView::setChannelName(const QString &name)
{
    m_frameTypeFilter->setToolTip(QStringLiteral("当前通道：%1").arg(name));
}

void CanTraceView::applyFilters()
{
    m_proxy->setColumnExact(TraceModel::ColFrameType, m_frameTypeFilter->currentData().toString());
    m_proxy->setColumnExact(TraceModel::ColCanType, m_canTypeFilter->currentData().toString());
    m_proxy->setColumnExact(TraceModel::ColDirection, m_dirFilter->currentData().toString());

    QString idText = m_idFilter->text().trimmed();
    if (idText.startsWith(QLatin1String("0x"), Qt::CaseInsensitive))
        idText = idText.mid(2);
    m_proxy->setColumnContains(TraceModel::ColId, idText);
    m_proxy->setColumnContains(TraceModel::ColData, m_dataFilter->text());
}

void CanTraceView::togglePaused()
{
    m_paused = !m_paused;
    m_pauseBtn->setText(m_paused ? QStringLiteral("继续") : QStringLiteral("暂停"));
}

void CanTraceView::clearAll()
{
    m_pending.clear();
    m_model->clearFrames();
    m_countLabel->setText(QStringLiteral("0 帧"));
}

void CanTraceView::applyDefaultColumnWidths()
{
    if (!m_table)
        return;

    // 各列默认宽度；最后一列（数据）由 stretchLastSection 自动铺满剩余空间
    static const struct
    {
        int column;
        int width;
    } kWidths[] = {
        {TraceModel::ColSeq, 60},        {TraceModel::ColTime, 110},
        {TraceModel::ColChannel, 130},   {TraceModel::ColId, 96},
        {TraceModel::ColFrameType, 80},  {TraceModel::ColCanType, 80},
        {TraceModel::ColDirection, 60},  {TraceModel::ColLength, 56},
    };
    for (const auto &item : kWidths)
        m_table->setColumnWidth(item.column, item.width);
}

void CanTraceView::onFramesLogged(const QVector<TraceFrame> &frames)
{
    if (frames.isEmpty())
        return;
    m_pending += frames;
    if (m_pending.size() > kMaxPendingRows)
        m_pending.remove(0, m_pending.size() - kMaxPendingRows / 2);
}

co::Task CanTraceView::flushLoop()
{
    while (true) {
        if (!co_await co::sleepFor(this, kFlushIntervalMs))
            co_return;

        if (m_paused || m_pending.isEmpty())
            continue;

        QScrollBar *bar = m_table->verticalScrollBar();
        const bool followBottom = m_autoScroll->isChecked() && bar->value() >= bar->maximum() - 2;

        const int batch = qMin<int>(m_pending.size(), kMaxRowsPerFlush);
        const QVector<TraceFrame> chunk = m_pending.mid(0, batch);
        m_pending.remove(0, batch);

        m_model->appendFrames(chunk);
        if (followBottom)
            m_table->scrollToBottom();

        m_countLabel->setText(QStringLiteral("%1 帧").arg(m_model->rowCount()));
    }
}
