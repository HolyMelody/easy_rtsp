#include "RTSPAnalysisPage.h"

#include <algorithm>

#include <QAction>
#include <QClipboard>
#include <QDateTime>
#include <QFileDialog>
#include <QFrame>
#include <QGuiApplication>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QListWidget>
#include <QMenu>
#include <QPalette>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextEdit>
#include <QToolButton>
#include <QVBoxLayout>
#include <QSignalBlocker>

#include "qcustomplot.h"
#include "ui/qt/AiChatDelegate.h"
#include "ui/qt/AiChatModel.h"
#include "ui/qt/ColorHintDelegate.h"
#include "ui/qt/UiTheme.h"

namespace nccs {

namespace {

QFrame* createMetricCard(QWidget* parent,
                         const QString& title,
                         QLabel*& valueLabel,
                         const QString& accentColor,
                         const QString& subtitle)
{
    auto* card = new QFrame(parent);
    card->setObjectName("MetricCard");

    auto* layout = new QVBoxLayout(card);
    layout->setContentsMargins(16, 14, 16, 14);
    layout->setSpacing(8);

    auto* titleLabel = new QLabel(title, card);
    titleLabel->setObjectName("MetricTitle");
    auto* valueWrapper = new QWidget(card);
    auto* valueLayout = new QVBoxLayout(valueWrapper);
    valueLayout->setContentsMargins(0, 0, 0, 0);
    valueLayout->setSpacing(4);

    valueLabel = new QLabel("100.0", valueWrapper);
    valueLabel->setObjectName("MetricValue");
    valueLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    auto* subtitleLabel = new QLabel(subtitle, valueWrapper);
    subtitleLabel->setObjectName("MetricSubtitle");

    valueLayout->addWidget(valueLabel);
    valueLayout->addWidget(subtitleLabel);

    layout->addWidget(titleLabel);
    layout->addWidget(valueWrapper, 1);
    card->setStyleSheet(QString(
        "QFrame#MetricCard{background:#FFFFFF;border:1px solid #E5E7EB;border-left:4px solid %1;border-radius:10px;}"
        "QLabel#MetricTitle{color:#6B7280;font-size:12px;font-weight:700;letter-spacing:0.2px;}"
        "QLabel#MetricValue{color:#111827;font-size:30px;font-weight:900;}"
        "QLabel#MetricSubtitle{color:#9CA3AF;font-size:12px;}"
    ).arg(accentColor));
    return card;
}

} // namespace

void RTSPAnalysisPage::setupSignalingView()
{
    m_signalingViewWidget = new QWidget(m_analysisTabs);
    m_signalingViewWidget->hide();
    auto* layout = new QVBoxLayout(m_signalingViewWidget);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(12);

    m_signalingViewWidget->setStyleSheet(
        "QWidget{background:#F8FAFC;}"
        "QFrame#signalingCard{background:#FFFFFF;border:1px solid #E2E8F0;border-radius:16px;}"
        "QLabel#signalingTitle{color:#0F172A;font-size:14px;font-weight:800;}"
        "QLabel#signalingHint{color:#64748B;font-size:12px;}"
        "QTableWidget#ModernTable{background:#FFFFFF;border:1px solid #E2E8F0;border-radius:12px;gridline-color:transparent;selection-background-color:#DBEAFE;selection-color:#0F172A;}"
        "QHeaderView::section{background:#F8FAFC;color:#475569;padding:10px 10px;border:none;border-bottom:1px solid #E2E8F0;font-weight:800;}"
    );

    auto* card = new QFrame(m_signalingViewWidget);
    card->setObjectName("signalingCard");
    auto* cardLayout = new QVBoxLayout(card);
    cardLayout->setContentsMargins(16, 16, 16, 16);
    cardLayout->setSpacing(10);
    auto* title = new QLabel("Signaling", card);
    title->setObjectName("signalingTitle");
    auto* hint = new QLabel("RTSP handshake, status, and headers organized as a premium table surface.", card);
    hint->setObjectName("signalingHint");
    hint->setWordWrap(true);
    cardLayout->addWidget(title);
    cardLayout->addWidget(hint);

    m_signalingTable = new QTableWidget(m_signalingViewWidget);
    m_signalingTable->setColumnCount(6);
    m_signalingTable->setHorizontalHeaderLabels(
        {"Timestamp (ms)", "Direction", "Method / Status", "Status", "Latency (ms)", "Headers"});
    m_signalingTable->setAlternatingRowColors(true);
    m_signalingTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_signalingTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_signalingTable->horizontalHeader()->setStretchLastSection(true);
    m_signalingTable->verticalHeader()->setVisible(false);
    m_signalingTable->setColumnWidth(0, 110);
    m_signalingTable->setColumnWidth(1, 90);
    m_signalingTable->setColumnWidth(2, 180);
    m_signalingTable->setColumnWidth(3, 80);
    m_signalingTable->setColumnWidth(4, 100);
    m_signalingTable->setColumnWidth(5, 520);
    m_signalingTable->setItemDelegate(new ColorHintDelegate(this));
    m_signalingTable->installEventFilter(this);
    m_signalingTable->setObjectName("ModernTable");
    cardLayout->addWidget(m_signalingTable);
    layout->addWidget(card);
}

void RTSPAnalysisPage::setupQoSCharts()
{
    auto* scrollArea = new QScrollArea(m_analysisTabs);
    scrollArea->hide();
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);

    auto* content = new QWidget(scrollArea);
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(16);
    content->setStyleSheet(
        "QWidget{background:#F8FAFC;}"
        "QFrame#qosCard{background:#FFFFFF;border:1px solid #E2E8F0;border-radius:16px;}"
        "QLabel#qosTitle{color:#0F172A;font-size:14px;font-weight:800;}"
        "QLabel#qosHint{color:#64748B;font-size:12px;}"
    );

    struct ChartCard {
        QFrame* container = nullptr;
        QCustomPlot* chart = nullptr;
        QCPGraph* graph = nullptr;
    };

    auto createChart = [content](const QString& title, const QString& hint, const QString& yAxisLabel, const QColor& color) {
        auto* container = new QFrame(content);
        container->setObjectName("qosCard");
        container->setMinimumHeight(250);
        auto* vbox = new QVBoxLayout(container);
        vbox->setContentsMargins(16, 16, 16, 16);
        vbox->setSpacing(10);
        auto* chartTitle = new QLabel(title, container);
        chartTitle->setObjectName("qosTitle");
        auto* chartHint = new QLabel(hint, container);
        chartHint->setObjectName("qosHint");
        chartHint->setWordWrap(true);
        auto* chart = new QCustomPlot(container);
        chart->setBackground(QBrush(Qt::white));
        chart->xAxis->setLabel("Time (s)");
        chart->yAxis->setLabel(yAxisLabel);
        chart->xAxis->setRange(0, 60);
        chart->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);

        auto* graph = chart->addGraph();
        graph->setPen(QPen(color, 2));
        graph->setBrush(QBrush(color.lighter(165)));

        vbox->addWidget(chartTitle);
        vbox->addWidget(chartHint);
        vbox->addWidget(chart);
        return ChartCard{container, chart, graph};
    };

    auto* waterLevelGroup = new QFrame(content);
    waterLevelGroup->setObjectName("qosCard");
    auto* waterLevelLayout = new QVBoxLayout(waterLevelGroup);
    waterLevelLayout->setContentsMargins(16, 16, 16, 16);
    waterLevelLayout->setSpacing(10);
    auto* waterLevelTitle = new QLabel("De-jitter Buffer Level", waterLevelGroup);
    waterLevelTitle->setObjectName("qosTitle");
    auto* waterLevelHint = new QLabel("Live playback water level for quick transport health scanning.", waterLevelGroup);
    waterLevelHint->setObjectName("qosHint");
    waterLevelHint->setWordWrap(true);
    m_jitterWaterLevel = new JitterWaterLevelWidget(waterLevelGroup);
    waterLevelLayout->addWidget(waterLevelTitle);
    waterLevelLayout->addWidget(waterLevelHint);
    waterLevelLayout->addWidget(m_jitterWaterLevel);
    layout->addWidget(waterLevelGroup);

    auto bitrateChart = createChart("Bitrate (kbps)", "Throughput trend for the active stream.", "kbps", QColor("#0D6EFD"));
    m_bitrateChart = bitrateChart.chart;
    m_bitrateGraph = bitrateChart.graph;
    layout->addWidget(bitrateChart.container);

    auto jitterChart = createChart("Jitter (ms)", "Transport variation and burstiness profile.", "ms", QColor("#FFC107"));
    m_jitterChart = jitterChart.chart;
    m_jitterGraph = jitterChart.graph;
    layout->addWidget(jitterChart.container);

    auto lossChart = createChart("Loss Rate (%)", "Packet loss surface for the current window.", "%", QColor("#DC3545"));
    m_lossChart = lossChart.chart;
    m_lossGraph = lossChart.graph;
    layout->addWidget(lossChart.container);

    layout->addStretch();
    scrollArea->setWidget(content);
    m_qosChartsWidget = scrollArea;
}

void RTSPAnalysisPage::setupScoreDashboard()
{
    m_scoreDashboardWidget = new QWidget(m_analysisTabs);
    m_scoreDashboardWidget->hide();
    m_scoreDashboardWidget->setStyleSheet(
        "QFrame#MatrixCard,QFrame#RemediationCard,QFrame#ActionCard{background:#FFFFFF;border:1px solid #E5E7EB;border-radius:10px;}"
        "QLabel#SectionTitle{color:#111827;font-size:14px;font-weight:700;}"
        "QLabel#SectionHint{color:#6B7280;font-size:12px;}"
        "QLabel#ScoreChip{background:#EFF6FF;color:#0F6CBD;border:1px solid #BFDBFE;border-radius:12px;padding:4px 10px;font-size:12px;font-weight:700;}"
        "QListWidget#RemediationList,QTableWidget#ModernTable{background:#FFFFFF;border:1px solid #E5E7EB;border-radius:8px;selection-background-color:#E8F2FF;selection-color:#111827;}"
        "QListWidget#RemediationList{padding:4px;}"
        "QListWidget#RemediationList::item{padding:8px 10px;border-radius:6px;}"
        "QListWidget#RemediationList::item:selected{background:#E8F2FF;}"
        "QTableWidget#ModernTable::item{padding:6px 8px;}"
        "QHeaderView::section{background:#F8FAFC;color:#475569;padding:8px 10px;border:none;border-bottom:1px solid #E5E7EB;font-weight:700;}"
        "QPushButton{min-height:34px;border-radius:8px;padding:7px 12px;}"
        "QPushButton#aiPrimaryButton,QPushButton{font-weight:600;}"
    );
    auto* mainLayout = new QVBoxLayout(m_scoreDashboardWidget);
    mainLayout->setContentsMargins(18, 18, 18, 18);
    mainLayout->setSpacing(16);

    auto* titleRow = new QHBoxLayout();
    auto* sectionTitle = new QLabel("Assessment Dashboard", m_scoreDashboardWidget);
    sectionTitle->setObjectName("SectionTitle");
    auto* sectionHint = new QLabel("Live scoring, compliance matrix, and remediation notes", m_scoreDashboardWidget);
    sectionHint->setObjectName("SectionHint");
    titleRow->addWidget(sectionTitle);
    titleRow->addSpacing(12);
    titleRow->addWidget(sectionHint, 1);
    mainLayout->addLayout(titleRow);

    auto* metricRow = new QHBoxLayout();
    metricRow->setSpacing(12);

    auto* overallCard = createMetricCard(m_scoreDashboardWidget, "Overall Score", m_overallScoreLabel, "#0F6CBD", "Combined health");
    m_scoreCategoryLabel = new QLabel("Excellent", overallCard);
    m_scoreCategoryLabel->setObjectName("ScoreChip");
    m_scoreCategoryLabel->setAlignment(Qt::AlignCenter);
    overallCard->layout()->addWidget(m_scoreCategoryLabel);
    metricRow->addWidget(overallCard, 1);

    metricRow->addWidget(createMetricCard(m_scoreDashboardWidget, "Signaling", m_complianceScoreLabel, "#107C10", "RTSP / SDP / session"));
    metricRow->addWidget(createMetricCard(m_scoreDashboardWidget, "Transport", m_transportScoreLabel, "#D97706", "QoS / loss / jitter"));
    metricRow->addWidget(createMetricCard(m_scoreDashboardWidget, "Codec", m_codecScoreLabel, "#7C3AED", "GOP / NALU / stability"));

    mainLayout->addLayout(metricRow);

    auto* matrixCard = new QFrame(m_scoreDashboardWidget);
    matrixCard->setObjectName("MatrixCard");
    auto* matrixLayout = new QVBoxLayout(matrixCard);
    matrixLayout->setContentsMargins(16, 14, 16, 14);
    matrixLayout->setSpacing(10);

    auto* matrixHeader = new QHBoxLayout();
    auto* matrixTitle = new QLabel("Compliance Matrix", matrixCard);
    matrixTitle->setObjectName("SectionTitle");
    auto* matrixHint = new QLabel("PASS / FAIL rows are color coded for quick scanning", matrixCard);
    matrixHint->setObjectName("SectionHint");
    matrixHeader->addWidget(matrixTitle);
    matrixHeader->addSpacing(12);
    matrixHeader->addWidget(matrixHint, 1);
    matrixLayout->addLayout(matrixHeader);

    m_complianceTable = new QTableWidget(matrixCard);
    m_complianceTable->setColumnCount(6);
    m_complianceTable->setHorizontalHeaderLabels(
        {"Status", "Dimension", "Checkpoint", "Standard", "Evidence", "Score"});
    m_complianceTable->setObjectName("ModernTable");
    m_complianceTable->setShowGrid(false);
    m_complianceTable->setAlternatingRowColors(false);
    m_complianceTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_complianceTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_complianceTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_complianceTable->setContextMenuPolicy(Qt::CustomContextMenu);
    m_complianceTable->verticalHeader()->setVisible(false);
    m_complianceTable->horizontalHeader()->setStretchLastSection(true);
    m_complianceTable->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_complianceTable->setWordWrap(true);
    m_complianceTable->setMaximumHeight(540);

    auto selectedMatrixRows = [this]() {
        if (!m_complianceTable || !m_complianceTable->selectionModel()) {
            return QVector<int>();
        }

        QVector<int> rows;
        const QModelIndexList selectedRows = m_complianceTable->selectionModel()->selectedRows();
        for (const QModelIndex& index : selectedRows) {
            if (index.isValid() && !rows.contains(index.row())) {
                rows.append(index.row());
            }
        }
        if (rows.isEmpty()) {
            const QList<QTableWidgetItem*> selectedItems = m_complianceTable->selectedItems();
            for (QTableWidgetItem* item : selectedItems) {
                if (item && !rows.contains(item->row())) {
                    rows.append(item->row());
                }
            }
        }
        if (rows.isEmpty() && m_complianceTable->currentRow() >= 0) {
            rows.append(m_complianceTable->currentRow());
        }
        std::sort(rows.begin(), rows.end());
        rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
        return rows;
    };

    auto selectedMatrixRowsText = [this, selectedMatrixRows]() {
        const QVector<int> rows = selectedMatrixRows();
        if (rows.isEmpty() || !m_complianceTable) {
            return QString();
        }

        QStringList lines;
        QStringList headers;
        for (int col = 0; col < m_complianceTable->columnCount(); ++col) {
            const QTableWidgetItem* header = m_complianceTable->horizontalHeaderItem(col);
            headers << (header ? header->text() : QString("Column %1").arg(col + 1));
        }
        lines << headers.join('\t');

        for (int row : rows) {
            QStringList cells;
            for (int col = 0; col < m_complianceTable->columnCount(); ++col) {
                const QTableWidgetItem* item = m_complianceTable->item(row, col);
                QString text = item ? item->text() : QString();
                text.replace('\n', ' ');
                text.replace('\r', ' ');
                cells << text;
            }
            lines << cells.join('\t');
        }
        return lines.size() > 1 ? lines.join('\n') : QString();
    };

    auto copySelectedMatrixRows = [selectedMatrixRowsText]() {
        const QString text = selectedMatrixRowsText();
        if (!text.isEmpty()) {
            QGuiApplication::clipboard()->setText(text);
        }
    };

    auto* copyShortcut = new QShortcut(QKeySequence::Copy, m_complianceTable);
    copyShortcut->setContext(Qt::WidgetWithChildrenShortcut);
    connect(copyShortcut, &QShortcut::activated, this, copySelectedMatrixRows);

    connect(m_complianceTable, &QWidget::customContextMenuRequested, this,
            [this, copySelectedMatrixRows](const QPoint& pos) {
        if (!m_complianceTable || !m_complianceTable->selectionModel()) {
            return;
        }
        const QModelIndex clicked = m_complianceTable->indexAt(pos);
        const QModelIndexList selectedRows = m_complianceTable->selectionModel()->selectedRows();
        if (clicked.isValid() && selectedRows.isEmpty()) {
            m_complianceTable->selectRow(clicked.row());
        }

        QMenu menu(m_complianceTable);
        QAction* copyAction = menu.addAction("Copy Row(s)");
        copyAction->setEnabled(!m_complianceTable->selectionModel()->selectedRows().isEmpty()
                               || m_complianceTable->currentRow() >= 0);
        if (menu.exec(m_complianceTable->viewport()->mapToGlobal(pos)) == copyAction) {
            copySelectedMatrixRows();
        }
    });
    matrixLayout->addWidget(m_complianceTable, 1);
    mainLayout->addWidget(matrixCard, 1);

    auto* bottomRow = new QHBoxLayout();
    bottomRow->setSpacing(12);

    auto* deductionCard = new QFrame(m_scoreDashboardWidget);
    deductionCard->setObjectName("RemediationCard");
    auto* deductionLayout = new QVBoxLayout(deductionCard);
    deductionLayout->setContentsMargins(16, 14, 16, 14);
    deductionLayout->setSpacing(10);
    auto* deductionHeader = new QHBoxLayout();
    auto* deductionTitle = new QLabel("Expert Remediation", deductionCard);
    deductionTitle->setObjectName("SectionTitle");
    auto* deductionHint = new QLabel("Prioritized actions for the current session", deductionCard);
    deductionHint->setObjectName("SectionHint");
    deductionHeader->addWidget(deductionTitle);
    deductionHeader->addSpacing(12);
    deductionHeader->addWidget(deductionHint, 1);
    deductionLayout->addLayout(deductionHeader);

    m_deductionList = new QListWidget(deductionCard);
    m_deductionList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_deductionList, &QListWidget::customContextMenuRequested, this, [this](const QPoint&) {
        setupDeductionContextMenu();
    });
    m_deductionList->setObjectName("RemediationList");
    deductionLayout->addWidget(m_deductionList, 1);
    bottomRow->addWidget(deductionCard, 2);

    auto* actionCard = new QFrame(m_scoreDashboardWidget);
    actionCard->setObjectName("ActionCard");
    auto* actionLayout = new QVBoxLayout(actionCard);
    actionLayout->setContentsMargins(16, 14, 16, 14);
    actionLayout->setSpacing(10);
    auto* actionTitle = new QLabel("Actions", actionCard);
    actionTitle->setObjectName("SectionTitle");
    auto* actionHint = new QLabel("Export the full report or copy the current recommendations", actionCard);
    actionHint->setObjectName("SectionHint");
    actionLayout->addWidget(actionTitle);
    actionLayout->addWidget(actionHint);

    auto* exportBtn = new QPushButton("Export Assessment Report", actionCard);
    auto* copyBtn = new QPushButton("Copy Recommendations", actionCard);
    connect(exportBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::exportDashboardMarkdown);
    connect(copyBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::copyDeductionsToClipboard);
    actionLayout->addWidget(exportBtn);
    actionLayout->addWidget(copyBtn);
    actionLayout->addStretch();
    bottomRow->addWidget(actionCard, 1);

    mainLayout->addLayout(bottomRow);
}

void RTSPAnalysisPage::setupNaluTimelineArea()
{
    m_naluTimelineWidget = new QWidget(m_analysisTabs);
    m_naluTimelineWidget->hide();
    auto* layout = new QVBoxLayout(m_naluTimelineWidget);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(12);
    m_naluTimelineWidget->setStyleSheet(
        "QWidget{background:#F8FAFC;}"
        "QFrame#gopCard{background:#FFFFFF;border:1px solid #E2E8F0;border-radius:16px;}"
        "QLabel#gopTitle{color:#0F172A;font-size:14px;font-weight:800;}"
        "QLabel#gopHint{color:#64748B;font-size:12px;}"
        "QLabel#gopStatus{color:#334155;font-size:12px;}"
    );

    auto* titleRow = new QHBoxLayout();
    auto* gopTitle = new QLabel("GOP Timeline", m_naluTimelineWidget);
    gopTitle->setObjectName("gopTitle");
    auto* gopHint = new QLabel("Card-first GOP analysis with live metadata, counts, and NALU compliance.", m_naluTimelineWidget);
    gopHint->setObjectName("gopHint");
    gopHint->setWordWrap(true);
    titleRow->addWidget(gopTitle);
    titleRow->addWidget(gopHint, 1);
    m_naluAutoScrollBtn = new QPushButton("Auto-scroll: ON", m_naluTimelineWidget);
    connect(m_naluAutoScrollBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onNaluAutoScrollToggled);
    titleRow->addWidget(m_naluAutoScrollBtn);
    layout->addLayout(titleRow);

    m_gopHealthLabel = new QLabel("Waiting for GOP metrics...", m_naluTimelineWidget);
    m_gopPatternLabel = new QLabel("Pattern: waiting...", m_naluTimelineWidget);
    m_gopCountLabel = new QLabel("Frame counters: waiting...", m_naluTimelineWidget);
    m_gopIntervalLabel = new QLabel("IDR interval: waiting...", m_naluTimelineWidget);
    m_metadataLabel = new QLabel("Stream metadata: waiting...", m_naluTimelineWidget);
    m_naluComplianceLabel = new QLabel("NALU compliance: waiting...", m_naluTimelineWidget);
    m_lossDetailsLabel = new QLabel("Loss summary: waiting...", m_naluTimelineWidget);

    auto* gopModeRow = new QHBoxLayout();
    gopModeRow->setContentsMargins(0, 4, 0, 2);
    gopModeRow->setSpacing(10);
    m_gopViewToggleBtn = new QPushButton("GOP View", m_naluTimelineWidget);
    m_gopViewToggleBtn->setCheckable(true);
    m_gopViewToggleBtn->setChecked(true);
    m_gopViewToggleBtn->setText("By GOP");
    m_gopViewToggleBtn->setCursor(Qt::PointingHandCursor);
    m_gopViewToggleBtn->setStyleSheet(
        "QPushButton{background:#EFF6FF;color:#0F6CBD;border:1px solid #BFDBFE;border-radius:14px;padding:6px 12px;font-weight:700;}"
        "QPushButton:checked{background:#DBEAFE;color:#0B5CAD;border-color:#93C5FD;}"
        "QPushButton:hover{background:#E0F2FE;}"
    );
    m_gopFollowToggleBtn = new QPushButton("Follow latest GOP", m_naluTimelineWidget);
    m_gopFollowToggleBtn->setCheckable(true);
    m_gopFollowToggleBtn->setChecked(true);
    m_gopFollowToggleBtn->setCursor(Qt::PointingHandCursor);
    m_gopFollowToggleBtn->setStyleSheet(
        "QPushButton{background:#ECFDF5;color:#047857;border:1px solid #A7F3D0;border-radius:14px;padding:6px 12px;font-weight:700;}"
        "QPushButton:checked{background:#D1FAE5;color:#065F46;border-color:#6EE7B7;}"
        "QPushButton:hover{background:#DCFCE7;}"
    );
    m_gopSummaryLabel = new QLabel("Mode: By GOP. Click a GOP card for detail. Ctrl+wheel toggles fallback frame view.", m_naluTimelineWidget);
    m_gopSummaryLabel->setWordWrap(true);
    m_gopSummaryLabel->setMinimumHeight(34);
    m_gopSummaryLabel->setObjectName("gopStatus");
    gopModeRow->addWidget(m_gopViewToggleBtn, 0, Qt::AlignLeft);
    gopModeRow->addWidget(m_gopFollowToggleBtn, 0, Qt::AlignLeft);
    gopModeRow->addWidget(m_gopSummaryLabel, 1, Qt::AlignVCenter);

    auto* summaryCard = new QFrame(m_naluTimelineWidget);
    summaryCard->setObjectName("gopCard");
    auto* summaryLayout = new QVBoxLayout(summaryCard);
    summaryLayout->setContentsMargins(16, 16, 16, 16);
    summaryLayout->setSpacing(8);
    summaryLayout->addWidget(m_gopHealthLabel);
    summaryLayout->addWidget(m_gopPatternLabel);
    summaryLayout->addWidget(m_gopCountLabel);
    summaryLayout->addWidget(m_gopIntervalLabel);
    summaryLayout->addWidget(m_metadataLabel);
    summaryLayout->addWidget(m_naluComplianceLabel);
    summaryLayout->addWidget(m_lossDetailsLabel);
    summaryLayout->addLayout(gopModeRow);
    layout->addWidget(summaryCard);

    auto* gopCard = new QFrame(m_naluTimelineWidget);
    gopCard->setObjectName("gopCard");
    auto* gopCardLayout = new QVBoxLayout(gopCard);
    gopCardLayout->setContentsMargins(16, 16, 16, 16);
    gopCardLayout->setSpacing(10);
    auto* gopCardTitle = new QLabel("GOP Overview", gopCard);
    gopCardTitle->setObjectName("gopTitle");
    auto* gopCardHint = new QLabel("Group-view timeline with stable visual weight and clear drill-down affordance.", gopCard);
    gopCardHint->setObjectName("gopHint");
    gopCardHint->setWordWrap(true);
    gopCardLayout->addWidget(gopCardTitle);
    gopCardLayout->addWidget(gopCardHint);

    m_gopBarWidget = new GopBarWidget(gopCard);
    m_gopBarWidget->setMinimumHeight(180);
    m_gopBarWidget->setGroupViewEnabled(true);
    gopCardLayout->addWidget(m_gopBarWidget);
    layout->addWidget(gopCard);

    auto* tableCard = new QFrame(m_naluTimelineWidget);
    tableCard->setObjectName("gopCard");
    auto* tableLayout = new QVBoxLayout(tableCard);
    tableLayout->setContentsMargins(16, 16, 16, 16);
    tableLayout->setSpacing(10);
    auto* tableTitle = new QLabel("NALU Table", tableCard);
    tableTitle->setObjectName("gopTitle");
    tableLayout->addWidget(tableTitle);
    m_naluTable = new QTableWidget(tableCard);
    m_naluTable->setColumnCount(3);
    m_naluTable->setHorizontalHeaderLabels({"PTS (ms)", "NALU Type", "Size (bytes)"});
    m_naluTable->horizontalHeader()->setStretchLastSection(true);
    m_naluTable->verticalHeader()->setVisible(false);
    m_naluTable->setAlternatingRowColors(true);
    m_naluTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_naluTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_naluTable->installEventFilter(this);
    m_naluTable->setItemDelegate(new ColorHintDelegate(this));
    m_naluTable->setObjectName("ModernTable");
    tableLayout->addWidget(m_naluTable, 1);
    layout->addWidget(tableCard, 1);

    m_naluBatchTimer = new QTimer(this);
    m_naluBatchTimer->setInterval(200);
    connect(m_naluBatchTimer, &QTimer::timeout, this, &RTSPAnalysisPage::onNaluBatchTimeout);
    m_naluBatchTimer->start();

    m_periodicUpdateTimer = new QTimer(this);
    m_periodicUpdateTimer->setInterval(2000);
    connect(m_periodicUpdateTimer, &QTimer::timeout, this, [this]() {
        updateScores();
        if (m_analysisTabs && m_analysisTabs->currentWidget() == m_sequenceDiagramWidget) {
            updateSequenceDiagram();
        }
    });
    m_periodicUpdateTimer->start();

    if (!m_uiRefreshTimer) {
        m_uiRefreshTimer = new QTimer(this);
        m_uiRefreshTimer->setSingleShot(true);
        m_uiRefreshTimer->setInterval(33);
        connect(m_uiRefreshTimer, &QTimer::timeout, this, &RTSPAnalysisPage::processDeferredUiRefresh);
    }
}

void RTSPAnalysisPage::setupAiAnalysisArea()
{
    auto* scrollArea = new QScrollArea(m_analysisTabs);
    scrollArea->hide();
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setStyleSheet("QScrollArea{background:transparent;border:none;} QScrollArea > QWidget > QWidget{background:transparent;}");

    auto* page = new QWidget(scrollArea);
    page->setObjectName("aiAnalysisRoot");
    page->setStyleSheet(nccs::theme::aiAnalysisPageStyle());
    auto* mainLayout = new QVBoxLayout(page);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    // Header strip (slim) — title · status pill · theme toggle
    auto* header = new QWidget(page);
    header->setObjectName("aiHeaderStrip");
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(18, 10, 18, 10);
    headerLayout->setSpacing(12);
    auto* title = new QLabel("AI Analysis", header);
    title->setObjectName("aiTitle");
    title->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    m_aiStatusLabel = new QLabel("Idle", header);
    m_aiStatusLabel->setObjectName("AiStatus");
    m_aiStatusLabel->setProperty("state", "idle");
    m_aiStatusLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    m_aiStatusLabel->setMaximumWidth(280);
    m_aiStatusLabel->setMinimumWidth(0);
    headerLayout->addWidget(title);
    headerLayout->addStretch(1);
    headerLayout->addWidget(m_aiStatusLabel);
    mainLayout->addWidget(header);

    auto* body = new QWidget(page);
    auto* bodyLayout = new QHBoxLayout(body);
    bodyLayout->setContentsMargins(18, 14, 18, 14);
    bodyLayout->setSpacing(0);
    auto* splitter = new QSplitter(Qt::Horizontal, body);
    splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(6);
    bodyLayout->addWidget(splitter);

    // Left rail: saved conversation list and session controls.
    auto* conversationSidebar = new QFrame(body);
    conversationSidebar->setObjectName("aiSidebarCard");
    conversationSidebar->setMinimumWidth(180);
    conversationSidebar->setMaximumWidth(240);
    auto* conversationSidebarLayout = new QVBoxLayout(conversationSidebar);
    conversationSidebarLayout->setContentsMargins(10, 10, 10, 10);
    conversationSidebarLayout->setSpacing(6);
    auto* conversationKicker = new QLabel("HISTORY", conversationSidebar);
    conversationKicker->setObjectName("aiSectionKicker");
    auto* conversationTitle = new QLabel("Conversations", conversationSidebar);
    conversationTitle->setObjectName("aiCardTitle");
    m_aiConversationList = new QListWidget(conversationSidebar);
    m_aiConversationList->setObjectName("AiConversationList");
    m_aiConversationList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_aiConversationList->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_aiConversationList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_aiConversationList->setFrameShape(QFrame::NoFrame);
    m_aiConversationList->setWordWrap(true);
    m_aiConversationList->setStyleSheet("QListWidget#AiConversationList{background:transparent;border:none;} QListWidget#AiConversationList::item{margin:3px 0;padding:7px 8px;border-radius:10px;border:1px solid rgba(148,163,184,0.35);} QListWidget#AiConversationList::item:selected{background:rgba(37,99,235,0.10);border-color:rgba(37,99,235,0.55);}");
    connect(m_aiConversationList, &QListWidget::currentRowChanged, this, &RTSPAnalysisPage::onAiSelectConversation);
    auto* conversationActions = new QHBoxLayout();
    conversationActions->setSpacing(4);
    m_aiNewChatBtn = new QPushButton("New", conversationSidebar);
    m_aiDeleteChatBtn = new QPushButton("Delete", conversationSidebar);
    m_aiNewChatBtn->setObjectName("aiGhostButton");
    m_aiDeleteChatBtn->setObjectName("aiGhostButton");
    m_aiNewChatBtn->setToolTip("Create a new conversation");
    m_aiDeleteChatBtn->setToolTip("Delete the selected conversation");
    connect(m_aiNewChatBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiNewConversation);
    connect(m_aiDeleteChatBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiDeleteConversation);
    conversationActions->addWidget(m_aiNewChatBtn, 1);
    conversationActions->addWidget(m_aiDeleteChatBtn, 1);
    conversationSidebarLayout->addWidget(conversationKicker);
    conversationSidebarLayout->addWidget(conversationTitle);
    conversationSidebarLayout->addWidget(m_aiConversationList, 1);
    conversationSidebarLayout->addLayout(conversationActions);
    conversationSidebarLayout->addStretch(0);
    m_aiSidebarWidget = conversationSidebar;
    splitter->addWidget(conversationSidebar);

    // Context preview kept hidden (data path still updates it; full preview opens via dialog in PR-2)
    m_aiContextPreview = new QTextEdit(page);
    m_aiContextPreview->setObjectName("AiEvidence");
    m_aiContextPreview->setReadOnly(true);
    m_aiContextPreview->hide();

    // Provider configuration card — reparented into the Config tab below.
    auto* configCard = new QFrame();
    configCard->setObjectName("aiSidebarCard");
    auto* configRoot = new QVBoxLayout(configCard);
    configRoot->setContentsMargins(16, 16, 16, 16);
    configRoot->setSpacing(10);
    auto* configKicker = new QLabel("PROVIDER", configCard);
    configKicker->setObjectName("aiSectionKicker");
    auto* configTitle = new QLabel("Configuration", configCard);
    configTitle->setObjectName("aiCardTitle");
    auto* configLayout = new QGridLayout();
    configLayout->setHorizontalSpacing(10);
    configLayout->setVerticalSpacing(10);
    configLayout->setContentsMargins(0, 4, 0, 0);
    configRoot->addWidget(configKicker);
    configRoot->addWidget(configTitle);
    configRoot->addLayout(configLayout);

    m_aiProviderCombo = new QComboBox(configCard);
    m_aiProviderCombo->setEditable(true);
    m_aiProviderCombo->setInsertPolicy(QComboBox::NoInsert);
    m_aiProviderCombo->setPlaceholderText("Provider name");
    if (m_aiProviderCombo->view()) m_aiProviderCombo->view()->setMinimumWidth(360);
    connect(m_aiProviderCombo, &QComboBox::currentIndexChanged, this, &RTSPAnalysisPage::onAiProviderSelectionChanged);

    m_aiBaseUrlInput = new QLineEdit(configCard);
    m_aiBaseUrlInput->setPlaceholderText("https://api.example.com/v1");
    m_aiModelCombo = new QComboBox(configCard);
    m_aiModelCombo->setEditable(true);
    m_aiModelCombo->setInsertPolicy(QComboBox::NoInsert);
    m_aiModelCombo->setPlaceholderText("model");
    if (m_aiModelCombo->view()) m_aiModelCombo->view()->setMinimumWidth(360);
    m_aiModelCombo->setToolTip("Hover or click to see full model id");
    m_aiRefreshModelsBtn = new QPushButton("Refresh", configCard);
    m_aiRefreshModelsBtn->setToolTip("Fetch models from the provider /v1/models endpoint.");
    m_aiApiKeyInput = new QLineEdit(configCard);
    m_aiApiKeyInput->setEchoMode(QLineEdit::Password);
    m_aiApiKeyInput->setPlaceholderText("API key");
    m_aiTimeoutInput = new QLineEdit(configCard);
    m_aiTimeoutInput->setPlaceholderText("15000");
    m_aiTimeoutInput->setToolTip("HTTP request timeout in ms");
    m_aiTemperatureInput = new QLineEdit(configCard);
    m_aiTemperatureInput->setPlaceholderText("0.2");
    m_aiTemperatureInput->setToolTip("Sampling temperature (ignored for reasoning models)");
    m_aiMaxTokensInput = new QLineEdit(configCard);
    m_aiMaxTokensInput->setPlaceholderText("16384");
    m_aiMaxTokensInput->setToolTip("Max completion tokens. Reasoning models are auto-bumped to ≥32768.");

    auto* providerLabel = new QLabel("Provider", configCard);
    providerLabel->setObjectName("aiFieldLabel");
    auto* baseUrlLabel = new QLabel("Base URL", configCard);
    baseUrlLabel->setObjectName("aiFieldLabel");
    auto* modelLabel = new QLabel("Model", configCard);
    modelLabel->setObjectName("aiFieldLabel");
    auto* apiKeyLabel = new QLabel("API Key", configCard);
    apiKeyLabel->setObjectName("aiFieldLabel");
    auto* timeoutLabel = new QLabel("Timeout", configCard);
    timeoutLabel->setObjectName("aiFieldLabel");
    auto* tempLabel = new QLabel("Temp", configCard);
    tempLabel->setObjectName("aiFieldLabel");
    auto* maxTokensLabel = new QLabel("Max Tokens", configCard);
    maxTokensLabel->setObjectName("aiFieldLabel");
    // 2-column layout: label (fixed) + input (stretch). Special rows that
    // pack two compact fields (Timeout / Temp) split column 1 internally.
    configLayout->setColumnStretch(0, 0);
    configLayout->setColumnStretch(1, 1);
    configLayout->addWidget(providerLabel, 0, 0);
    configLayout->addWidget(m_aiProviderCombo, 0, 1);
    configLayout->addWidget(baseUrlLabel, 1, 0);
    configLayout->addWidget(m_aiBaseUrlInput, 1, 1);

    // Model row: combo + small refresh button on the right
    auto* modelRow = new QHBoxLayout();
    modelRow->setSpacing(6);
    modelRow->setContentsMargins(0, 0, 0, 0);
    modelRow->addWidget(m_aiModelCombo, 1);
    modelRow->addWidget(m_aiRefreshModelsBtn, 0);
    m_aiRefreshModelsBtn->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    configLayout->addWidget(modelLabel, 2, 0);
    configLayout->addLayout(modelRow, 2, 1);

    configLayout->addWidget(apiKeyLabel, 3, 0);
    configLayout->addWidget(m_aiApiKeyInput, 3, 1);

    // Timeout / Temp packed on one row to save vertical space
    auto* sampleRow = new QHBoxLayout();
    sampleRow->setSpacing(6);
    sampleRow->setContentsMargins(0, 0, 0, 0);
    sampleRow->addWidget(m_aiTimeoutInput, 1);
    sampleRow->addWidget(tempLabel, 0);
    sampleRow->addWidget(m_aiTemperatureInput, 1);
    configLayout->addWidget(timeoutLabel, 4, 0);
    configLayout->addLayout(sampleRow, 4, 1);

    configLayout->addWidget(maxTokensLabel, 5, 0);
    configLayout->addWidget(m_aiMaxTokensInput, 5, 1);

    auto* configActions = new QHBoxLayout();
    configActions->setSpacing(6);
    m_aiSaveConfigBtn = new QPushButton("Save Config", configCard);
    m_aiDeleteConfigBtn = new QPushButton("Delete", configCard);
    m_aiTestConnectionBtn = new QPushButton("Test", configCard);
    m_aiTestConnectionBtn->setToolTip("Test Connection");
    m_aiSaveConfigBtn->setObjectName("aiPrimaryButton");
    m_aiDeleteConfigBtn->setObjectName("aiGhostButton");
    m_aiTestConnectionBtn->setObjectName("aiGhostButton");
    connect(m_aiSaveConfigBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiSaveConfig);
    connect(m_aiDeleteConfigBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiDeleteConfig);
    connect(m_aiTestConnectionBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiTestConnection);
    connect(m_aiRefreshModelsBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiRefreshModels);
    configActions->addWidget(m_aiSaveConfigBtn, 1);
    configActions->addWidget(m_aiTestConnectionBtn, 1);
    configActions->addWidget(m_aiDeleteConfigBtn, 0);
    configLayout->addLayout(configActions, 6, 0, 1, 2);

    // Test tool call button for debugging
    auto* testToolActions = new QHBoxLayout();
    testToolActions->setSpacing(6);
    m_aiTestToolCallBtn = new QPushButton("Test Tool Call", configCard);
    m_aiTestToolCallBtn->setObjectName("aiTestToolButton");
    m_aiTestToolCallBtn->setToolTip("Trigger a sample AI tool call to verify Tools side panel");
    connect(m_aiTestToolCallBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiTestToolCall);
    testToolActions->addWidget(m_aiTestToolCallBtn, 1);
    configLayout->addLayout(testToolActions, 7, 0, 1, 2);

    configRoot->addStretch(1);  // push the form to the top of the tab body

    // Center column — chat list + input bar
    auto* centerCol = new QWidget(page);
    auto* centerLayout = new QVBoxLayout(centerCol);
    centerLayout->setContentsMargins(0, 0, 0, 0);
    centerLayout->setSpacing(12);

    auto* resultPanel = new QFrame(centerCol);
    resultPanel->setObjectName("aiResultPanel");
    auto* resultLayout = new QVBoxLayout(resultPanel);
    resultLayout->setContentsMargins(14, 12, 14, 14);
    resultLayout->setSpacing(8);
    auto* resultHeader = new QHBoxLayout();
    auto* resultTitle = new QLabel("Conversation", resultPanel);
    resultTitle->setObjectName("aiCardTitle");
    m_aiExportChatBtn = new QPushButton("Export Chat", resultPanel);
    m_aiClearChatBtn = new QPushButton("Clear", resultPanel);
    m_aiExportChatBtn->setObjectName("aiGhostButton");
    m_aiClearChatBtn->setObjectName("aiGhostButton");
    m_aiExportChatBtn->setToolTip("Export chat history");
    m_aiClearChatBtn->setToolTip("Clear current chat");
    for (auto* b : {m_aiExportChatBtn, m_aiClearChatBtn}) {
        b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }
    connect(m_aiExportChatBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiExportChatHistory);
    connect(m_aiClearChatBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiClearChatHistory);
    resultHeader->addWidget(resultTitle, 1);
    resultHeader->addWidget(m_aiExportChatBtn);
    resultHeader->addWidget(m_aiClearChatBtn);
    resultLayout->addLayout(resultHeader);

    m_aiChatModel = new AiChatModel(this);
    m_aiChatDelegate = new AiChatDelegate(this);
    m_aiChatListView = new QListView(resultPanel);
    m_aiChatListView->setObjectName("AiChatList");
    m_aiChatListView->setModel(m_aiChatModel);
    m_aiChatListView->setItemDelegate(m_aiChatDelegate);
    m_aiChatListView->setSelectionMode(QAbstractItemView::NoSelection);
    m_aiChatListView->setFocusPolicy(Qt::NoFocus);
    m_aiChatListView->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_aiChatListView->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_aiChatListView->setUniformItemSizes(false);
    m_aiChatListView->setWordWrap(true);
    m_aiChatListView->setFrameShape(QFrame::NoFrame);
    // Smooth wheel scrolling: small step so a single notch moves a few lines,
    // not a full chat bubble (which can be 300+ px tall).
    if (auto* bar = m_aiChatListView->verticalScrollBar()) {
        bar->setSingleStep(24);
    }
    // Invalidate per-row layout cache when viewport width changes so wrapped
    // markdown re-measures at the new width.
    m_aiChatListView->viewport()->installEventFilter(this);
    resultLayout->addWidget(m_aiChatListView, 1);

    // Hidden legacy QTextBrowser (kept null — old refs preserved compile-safe)
    m_aiResultView = nullptr;

    centerLayout->addWidget(resultPanel, 1);

    auto* inputBar = new QFrame(centerCol);
    inputBar->setObjectName("aiInputBar");
    auto* inputLayout = new QVBoxLayout(inputBar);
    inputLayout->setContentsMargins(14, 12, 14, 12);
    inputLayout->setSpacing(8);
    m_aiQuestionInput = new QTextEdit(inputBar);
    m_aiQuestionInput->setObjectName("ChatInput");
    m_aiQuestionInput->setPlaceholderText("Ask about the current diagnostic session.");
    m_aiQuestionInput->setMaximumHeight(110);
    m_aiQuestionInput->installEventFilter(this);
    inputLayout->addWidget(m_aiQuestionInput);

    auto* taskActions = new QHBoxLayout();
    m_aiRunBtn = new QPushButton("Send", inputBar);
    m_aiRunBtn->setObjectName("aiSendButton");
    m_aiOpenWebChatBtn = new QPushButton("Open Web Chat", inputBar);
    m_aiOpenWebChatBtn->setObjectName("aiGhostButton");
    m_aiOpenWebChatBtn->setToolTip("Start or open the local browser chat server");
    m_aiCopyContextBtn = new QPushButton("Copy", inputBar);
    m_aiCopyContextBtn->setObjectName("aiGhostButton");
    m_aiCopyContextBtn->setToolTip("Copy AI context JSON");
    m_aiExportContextBtn = new QPushButton("Export Context", inputBar);
    m_aiExportContextBtn->setObjectName("aiGhostButton");
    m_aiExportContextBtn->setToolTip("Export AI context JSON to file");
    for (auto* b : {m_aiOpenWebChatBtn, m_aiCopyContextBtn, m_aiExportContextBtn, m_aiRunBtn}) {
        b->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }
    connect(m_aiRunBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiRunAnalysis);
    connect(m_aiOpenWebChatBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiOpenWebChat);
    connect(m_aiCopyContextBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiCopyContext);
    connect(m_aiExportContextBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiExportContext);
    taskActions->addStretch(1);
    taskActions->addWidget(m_aiOpenWebChatBtn);
    taskActions->addWidget(m_aiCopyContextBtn);
    taskActions->addWidget(m_aiExportContextBtn);
    taskActions->addWidget(m_aiRunBtn);
    inputLayout->addLayout(taskActions);
    centerLayout->addWidget(inputBar, 0);

    splitter->addWidget(centerCol);

    // Right rail: tabbed Config / Evidence / Tools — each tab gets full vertical height
    auto* rightRail = new QTabWidget();
    rightRail->setObjectName("aiRightRail");
    rightRail->setDocumentMode(true);
    rightRail->setMinimumWidth(280);

    // --- Config tab ---
    auto* configTabContainer = new QWidget();
    auto* configTabLayout = new QVBoxLayout(configTabContainer);
    configTabLayout->setContentsMargins(0, 0, 0, 0);
    configTabLayout->setSpacing(0);
    configTabLayout->addWidget(configCard);
    rightRail->addTab(configTabContainer, "Config");

    // --- Evidence tab ---
    auto* evidenceTab = new QFrame();
    evidenceTab->setObjectName("aiEvidencePanel");
    auto* evidenceLayout = new QVBoxLayout(evidenceTab);
    evidenceLayout->setContentsMargins(14, 14, 14, 14);
    evidenceLayout->setSpacing(8);
    m_aiEvidenceList = new QListWidget(evidenceTab);
    m_aiEvidenceList->setFrameShape(QFrame::NoFrame);
    m_aiEvidenceList->setSelectionMode(QAbstractItemView::NoSelection);
    m_aiEvidenceList->setFocusPolicy(Qt::NoFocus);
    m_aiEvidenceList->setStyleSheet("QListWidget{background:transparent;border:none;} QListWidget::item{margin:4px 0;}");
    m_aiEvidenceList->setWordWrap(true);
    evidenceLayout->addWidget(m_aiEvidenceList, 1);
    rightRail->addTab(evidenceTab, "Evidence");

    // --- Tools tab ---
    auto* toolsTab = new QFrame();
    toolsTab->setObjectName("aiEvidencePanel");
    auto* toolsLayout = new QVBoxLayout(toolsTab);
    toolsLayout->setContentsMargins(14, 14, 14, 14);
    toolsLayout->setSpacing(8);
    m_aiToolCallList = new QListWidget(toolsTab);
    m_aiToolCallList->setFrameShape(QFrame::NoFrame);
    m_aiToolCallList->setSelectionMode(QAbstractItemView::NoSelection);
    m_aiToolCallList->setFocusPolicy(Qt::NoFocus);
    m_aiToolCallList->setStyleSheet("QListWidget{background:transparent;border:none;} QListWidget::item{margin:4px 0;}");
    m_aiToolCallList->setWordWrap(true);
    toolsLayout->addWidget(m_aiToolCallList, 1);
    rightRail->addTab(toolsTab, "Tools");

    splitter->addWidget(rightRail);
    splitter->setStretchFactor(0, 1);   // chat grows
    splitter->setStretchFactor(1, 0);   // rail stays at preferred width
    splitter->setSizes({200, 840, 300});

    mainLayout->addWidget(body, 1);

    scrollArea->setWidget(page);
    m_aiAnalysisWidget = scrollArea;
    loadAiChatHistory();
    // Load the persisted conversation list before the first render so the
    // active conversation and the web API surface start from the same state.
    loadAiConversations();
    renderAiChatHistory();
}

} // namespace nccs
