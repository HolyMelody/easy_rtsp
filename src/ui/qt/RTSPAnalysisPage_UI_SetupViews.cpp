#include "RTSPAnalysisPage.h"

#include <QDateTime>
#include <QGroupBox>
#include <QHeaderView>
#include <QMenu>
#include <QPalette>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTableWidget>
#include <QTextEdit>
#include <QVBoxLayout>

#include "qcustomplot.h"
#include "ui/qt/ColorHintDelegate.h"

namespace nccs {

void RTSPAnalysisPage::setupSignalingView()
{
    m_signalingViewWidget = new QWidget(this);
    auto* layout = new QVBoxLayout(m_signalingViewWidget);
    layout->setContentsMargins(10, 10, 10, 10);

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

    layout->addWidget(m_signalingTable);
}

void RTSPAnalysisPage::setupQoSCharts()
{
    auto* scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);

    auto* content = new QWidget(scrollArea);
    auto* layout = new QVBoxLayout(content);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(15);

    auto createChart = [this](const QString& title, const QString& yAxisLabel, const QColor& color) {
        auto* container = new QGroupBox(title, this);
        container->setMinimumHeight(250);
        auto* vbox = new QVBoxLayout(container);
        auto* chart = new QCustomPlot(container);
        chart->setBackground(QBrush(Qt::white));
        chart->xAxis->setLabel("Time (s)");
        chart->yAxis->setLabel(yAxisLabel);
        chart->xAxis->setRange(0, 60);
        chart->setInteractions(QCP::iRangeDrag | QCP::iRangeZoom);

        auto* graph = chart->addGraph();
        graph->setPen(QPen(color, 2));
        graph->setBrush(QBrush(color.lighter(165)));

        vbox->addWidget(chart);
        return std::make_pair(chart, graph);
    };

    auto* waterLevelGroup = new QGroupBox("De-jitter Buffer Level", content);
    auto* waterLevelLayout = new QVBoxLayout(waterLevelGroup);
    m_jitterWaterLevel = new JitterWaterLevelWidget(waterLevelGroup);
    waterLevelLayout->addWidget(m_jitterWaterLevel);
    layout->addWidget(waterLevelGroup);

    auto bitrateChart = createChart("Bitrate (kbps)", "kbps", QColor("#0D6EFD"));
    m_bitrateChart = bitrateChart.first;
    m_bitrateGraph = bitrateChart.second;
    layout->addWidget(m_bitrateChart->parentWidget());

    auto jitterChart = createChart("Jitter (ms)", "ms", QColor("#FFC107"));
    m_jitterChart = jitterChart.first;
    m_jitterGraph = jitterChart.second;
    layout->addWidget(m_jitterChart->parentWidget());

    auto lossChart = createChart("Loss Rate (%)", "%", QColor("#DC3545"));
    m_lossChart = lossChart.first;
    m_lossGraph = lossChart.second;
    layout->addWidget(m_lossChart->parentWidget());

    layout->addStretch();
    scrollArea->setWidget(content);
    m_qosChartsWidget = scrollArea;
}

void RTSPAnalysisPage::setupScoreDashboard()
{
    m_scoreDashboardWidget = new QWidget(this);
    auto* mainLayout = new QVBoxLayout(m_scoreDashboardWidget);
    mainLayout->setContentsMargins(20, 20, 20, 20);
    mainLayout->setSpacing(16);

    auto* topLayout = new QHBoxLayout();

    auto* summaryCard = new QFrame(m_scoreDashboardWidget);
    summaryCard->setObjectName("ScoreCard");
    summaryCard->setMinimumSize(240, 180);
    auto* summaryLayout = new QVBoxLayout(summaryCard);

    auto* scoreTitle = new QLabel("Overall Score", summaryCard);
    scoreTitle->setAlignment(Qt::AlignCenter);
    m_overallScoreLabel = new QLabel("100.0", summaryCard);
    m_overallScoreLabel->setAlignment(Qt::AlignCenter);
    m_scoreCategoryLabel = new QLabel("Excellent", summaryCard);
    m_scoreCategoryLabel->setAlignment(Qt::AlignCenter);

    summaryLayout->addWidget(scoreTitle);
    summaryLayout->addWidget(m_overallScoreLabel);
    summaryLayout->addWidget(m_scoreCategoryLabel);
    topLayout->addWidget(summaryCard, 1);

    auto* detailCard = new QGroupBox("Dimension Summary", m_scoreDashboardWidget);
    auto* detailLayout = new QVBoxLayout(detailCard);

    auto addRow = [&](const QString& name, QLabel*& target) {
        auto* row = new QHBoxLayout();
        row->addWidget(new QLabel(name, detailCard));
        row->addStretch();
        target = new QLabel("0 / 100", detailCard);
        row->addWidget(target);
        detailLayout->addLayout(row);
    };

    addRow("Signaling", m_complianceScoreLabel);
    addRow("Transport", m_transportScoreLabel);
    addRow("Codec", m_codecScoreLabel);
    topLayout->addWidget(detailCard, 1);

    mainLayout->addLayout(topLayout);

    auto* matrixGroup = new QGroupBox("Compliance Matrix", m_scoreDashboardWidget);
    auto* matrixLayout = new QVBoxLayout(matrixGroup);
    m_complianceTable = new QTableWidget(matrixGroup);
    m_complianceTable->setColumnCount(6);
    m_complianceTable->setHorizontalHeaderLabels(
        {"Status", "Dimension", "Checkpoint", "Standard", "Evidence", "Score"});
    m_complianceTable->horizontalHeader()->setStretchLastSection(true);
    matrixLayout->addWidget(m_complianceTable);
    mainLayout->addWidget(matrixGroup, 1);

    auto* bottomLayout = new QHBoxLayout();

    auto* deductionGroup = new QGroupBox("Expert Remediation", m_scoreDashboardWidget);
    auto* deductionLayout = new QVBoxLayout(deductionGroup);
    m_deductionList = new QListWidget(deductionGroup);
    m_deductionList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_deductionList, &QListWidget::customContextMenuRequested, this, [this](const QPoint&) {
        setupDeductionContextMenu();
    });
    deductionLayout->addWidget(m_deductionList);
    bottomLayout->addWidget(deductionGroup, 1);

    auto* actionLayout = new QVBoxLayout();
    auto* exportBtn = new QPushButton("Export Assessment Report", m_scoreDashboardWidget);
    auto* copyBtn = new QPushButton("Copy Recommendations", m_scoreDashboardWidget);
    connect(exportBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::exportDashboardMarkdown);
    connect(copyBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::copyDeductionsToClipboard);
    actionLayout->addWidget(exportBtn);
    actionLayout->addWidget(copyBtn);
    actionLayout->addStretch();
    bottomLayout->addLayout(actionLayout);

    mainLayout->addLayout(bottomLayout);
}

void RTSPAnalysisPage::setupNaluTimelineArea()
{
    m_naluTimelineWidget = new QWidget(this);
    auto* layout = new QVBoxLayout(m_naluTimelineWidget);
    layout->setContentsMargins(10, 10, 10, 10);

    auto* titleRow = new QHBoxLayout();
    titleRow->addWidget(new QLabel("GOP Timeline", m_naluTimelineWidget));
    titleRow->addStretch();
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

    layout->addWidget(m_gopHealthLabel);
    layout->addWidget(m_gopPatternLabel);
    layout->addWidget(m_gopCountLabel);
    layout->addWidget(m_gopIntervalLabel);
    layout->addWidget(m_metadataLabel);
    layout->addWidget(m_naluComplianceLabel);
    layout->addWidget(m_lossDetailsLabel);

    m_gopBarWidget = new GopBarWidget(m_naluTimelineWidget);
    m_gopBarWidget->setMinimumHeight(90);
    layout->addWidget(m_gopBarWidget);

    m_naluTable = new QTableWidget(m_naluTimelineWidget);
    m_naluTable->setColumnCount(3);
    m_naluTable->setHorizontalHeaderLabels({"PTS (ms)", "NALU Type", "Size (bytes)"});
    m_naluTable->horizontalHeader()->setStretchLastSection(true);
    m_naluTable->verticalHeader()->setVisible(false);
    m_naluTable->setAlternatingRowColors(true);
    m_naluTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_naluTable->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_naluTable->installEventFilter(this);
    m_naluTable->setItemDelegate(new ColorHintDelegate(this));
    layout->addWidget(m_naluTable, 1);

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
}

} // namespace nccs
