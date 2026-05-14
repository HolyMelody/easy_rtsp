#include "RTSPAnalysisPage.h"

#include <QDateTime>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QHBoxLayout>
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

void RTSPAnalysisPage::setupAiAnalysisArea()
{
    auto* scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);

    auto* page = new QWidget(scrollArea);
    auto* mainLayout = new QVBoxLayout(page);
    mainLayout->setContentsMargins(18, 18, 18, 18);
    mainLayout->setSpacing(14);

    auto* header = new QFrame(page);
    header->setObjectName("aiHeader");
    header->setStyleSheet("QFrame#aiHeader{background:#FFFFFF;border:1px solid #D8E0EA;border-radius:8px;}");
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(14, 10, 14, 10);
    auto* title = new QLabel("AI Analysis", header);
    title->setStyleSheet("font-size:18px;font-weight:700;color:#0F172A;");
    m_aiStatusLabel = new QLabel("AI service not configured", header);
    m_aiStatusLabel->setStyleSheet("padding:6px 10px;border-radius:8px;background:#FFF7ED;color:#9A3412;font-weight:600;");
    headerLayout->addWidget(title);
    headerLayout->addStretch();
    headerLayout->addWidget(m_aiStatusLabel);
    mainLayout->addWidget(header);

    auto* topRow = new QHBoxLayout();
    topRow->setSpacing(14);

    auto* configGroup = new QGroupBox("Provider Configuration", page);
    configGroup->setMinimumWidth(360);
    auto* configLayout = new QGridLayout(configGroup);
    configLayout->setContentsMargins(14, 18, 14, 14);
    configLayout->setHorizontalSpacing(10);
    configLayout->setVerticalSpacing(10);

    m_aiProviderCombo = new QComboBox(configGroup);
    m_aiProviderCombo->setEditable(true);
    m_aiProviderCombo->setInsertPolicy(QComboBox::NoInsert);
    m_aiProviderCombo->setPlaceholderText("Provider name");
    connect(m_aiProviderCombo, &QComboBox::currentIndexChanged, this, &RTSPAnalysisPage::onAiProviderSelectionChanged);

    m_aiBaseUrlInput = new QLineEdit(configGroup);
    m_aiBaseUrlInput->setPlaceholderText("https://api.example.com/v1");
    m_aiModelInput = new QLineEdit(configGroup);
    m_aiModelInput->setPlaceholderText("model");
    m_aiApiKeyInput = new QLineEdit(configGroup);
    m_aiApiKeyInput->setEchoMode(QLineEdit::Password);
    m_aiApiKeyInput->setPlaceholderText("API key");
    m_aiTimeoutInput = new QLineEdit(configGroup);
    m_aiTimeoutInput->setPlaceholderText("15000");
    m_aiTemperatureInput = new QLineEdit(configGroup);
    m_aiTemperatureInput->setPlaceholderText("0.2");

    configLayout->addWidget(new QLabel("Provider", configGroup), 0, 0);
    configLayout->addWidget(m_aiProviderCombo, 0, 1, 1, 3);
    configLayout->addWidget(new QLabel("Base URL", configGroup), 1, 0);
    configLayout->addWidget(m_aiBaseUrlInput, 1, 1, 1, 3);
    configLayout->addWidget(new QLabel("Model", configGroup), 2, 0);
    configLayout->addWidget(m_aiModelInput, 2, 1, 1, 3);
    configLayout->addWidget(new QLabel("API Key", configGroup), 3, 0);
    configLayout->addWidget(m_aiApiKeyInput, 3, 1, 1, 3);
    configLayout->addWidget(new QLabel("Timeout", configGroup), 4, 0);
    configLayout->addWidget(m_aiTimeoutInput, 4, 1);
    configLayout->addWidget(new QLabel("Temp", configGroup), 4, 2);
    configLayout->addWidget(m_aiTemperatureInput, 4, 3);

    auto* configActions = new QHBoxLayout();
    m_aiSaveConfigBtn = new QPushButton("Save", configGroup);
    m_aiDeleteConfigBtn = new QPushButton("Delete", configGroup);
    m_aiTestConnectionBtn = new QPushButton("Test Connection", configGroup);
    connect(m_aiSaveConfigBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiSaveConfig);
    connect(m_aiDeleteConfigBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiDeleteConfig);
    connect(m_aiTestConnectionBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiTestConnection);
    configActions->addWidget(m_aiSaveConfigBtn);
    configActions->addWidget(m_aiDeleteConfigBtn);
    configActions->addWidget(m_aiTestConnectionBtn);
    configActions->addStretch();
    configLayout->addLayout(configActions, 5, 0, 1, 4);
    topRow->addWidget(configGroup, 1);

    auto* taskGroup = new QGroupBox("Diagnosis Request", page);
    auto* taskLayout = new QVBoxLayout(taskGroup);
    taskLayout->setContentsMargins(14, 18, 14, 14);
    taskLayout->setSpacing(10);
    m_aiQuestionInput = new QTextEdit(taskGroup);
    m_aiQuestionInput->setPlaceholderText("Ask about the current diagnostic session.");
    m_aiQuestionInput->setMaximumHeight(120);
    taskLayout->addWidget(m_aiQuestionInput);
    auto* taskActions = new QHBoxLayout();
    m_aiRunBtn = new QPushButton("Run Analysis", taskGroup);
    m_aiCopyContextBtn = new QPushButton("Copy Context", taskGroup);
    m_aiExportContextBtn = new QPushButton("Export Context", taskGroup);
    connect(m_aiRunBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiRunAnalysis);
    connect(m_aiCopyContextBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiCopyContext);
    connect(m_aiExportContextBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiExportContext);
    taskActions->addWidget(m_aiRunBtn);
    taskActions->addWidget(m_aiCopyContextBtn);
    taskActions->addWidget(m_aiExportContextBtn);
    taskActions->addStretch();
    taskLayout->addLayout(taskActions);
    topRow->addWidget(taskGroup, 2);
    mainLayout->addLayout(topRow);

    auto* bodyRow = new QHBoxLayout();
    bodyRow->setSpacing(14);

    auto* contextGroup = new QGroupBox("Evidence Snapshot", page);
    auto* contextLayout = new QVBoxLayout(contextGroup);
    contextLayout->setContentsMargins(14, 18, 14, 14);
    m_aiContextPreview = new QTextEdit(contextGroup);
    m_aiContextPreview->setReadOnly(true);
    m_aiContextPreview->setPlaceholderText("Context preview is generated on demand.");
    contextLayout->addWidget(m_aiContextPreview);
    bodyRow->addWidget(contextGroup, 1);

    auto* resultGroup = new QGroupBox("AI Result", page);
    auto* resultLayout = new QVBoxLayout(resultGroup);
    resultLayout->setContentsMargins(14, 18, 14, 14);
    auto* resultActions = new QHBoxLayout();
    m_aiCopyResultBtn = new QPushButton("Copy Answer", resultGroup);
    connect(m_aiCopyResultBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiCopyResult);
    resultActions->addStretch();
    resultActions->addWidget(m_aiCopyResultBtn);
    resultLayout->addLayout(resultActions);
    m_aiResultView = new QTextEdit(resultGroup);
    m_aiResultView->setReadOnly(true);
    m_aiResultView->setPlaceholderText("Online AI calls are disabled by default.");
    resultLayout->addWidget(m_aiResultView);
    bodyRow->addWidget(resultGroup, 1);
    mainLayout->addLayout(bodyRow, 1);

    scrollArea->setWidget(page);
    m_aiAnalysisWidget = scrollArea;
}

} // namespace nccs
