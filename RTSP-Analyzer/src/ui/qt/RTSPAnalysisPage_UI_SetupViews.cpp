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
#include <QMenu>
#include <QPalette>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QTableWidget>
#include <QTextEdit>
#include <QVBoxLayout>

#include "qcustomplot.h"
#include "ui/qt/ColorHintDelegate.h"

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
    matrixLayout->setContentsMargins(0, 0, 0, 0);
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
    m_naluTimelineWidget = new QWidget(this);
    auto* layout = new QVBoxLayout(m_naluTimelineWidget);
    layout->setContentsMargins(10, 10, 10, 10);
    layout->setSpacing(8);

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

    auto* gopModeRow = new QHBoxLayout();
    gopModeRow->setContentsMargins(0, 4, 0, 2);
    gopModeRow->setSpacing(10);
    m_gopViewToggleBtn = new QPushButton("GOP View", m_naluTimelineWidget);
    m_gopViewToggleBtn->setCheckable(true);
    m_gopViewToggleBtn->setChecked(true);
    m_gopViewToggleBtn->setText("按 GOP");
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
    m_gopSummaryLabel = new QLabel("Mode: 按 GOP. Click a GOP card for detail. Ctrl+wheel toggles fallback frame view.", m_naluTimelineWidget);
    m_gopSummaryLabel->setWordWrap(true);
    m_gopSummaryLabel->setMinimumHeight(34);
    m_gopSummaryLabel->setStyleSheet("color:#64748B;font-size:12px;");
    gopModeRow->addWidget(m_gopViewToggleBtn, 0, Qt::AlignLeft);
    gopModeRow->addWidget(m_gopFollowToggleBtn, 0, Qt::AlignLeft);
    gopModeRow->addWidget(m_gopSummaryLabel, 1, Qt::AlignVCenter);

    layout->addWidget(m_gopHealthLabel);
    layout->addWidget(m_gopPatternLabel);
    layout->addWidget(m_gopCountLabel);
    layout->addWidget(m_gopIntervalLabel);
    layout->addWidget(m_metadataLabel);
    layout->addWidget(m_naluComplianceLabel);
    layout->addWidget(m_lossDetailsLabel);
    layout->addLayout(gopModeRow);

    m_gopBarWidget = new GopBarWidget(m_naluTimelineWidget);
    m_gopBarWidget->setMinimumHeight(180);
    m_gopBarWidget->setGroupViewEnabled(true);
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
    page->setObjectName("aiPage");
    page->setStyleSheet(
        "QWidget#aiPage{background:#FFFFFF;}"
        "QFrame#aiHeader{background:#FFFFFF;border:none;border-bottom:1px solid #F3F4F6;}"
        "QLabel#aiTitle{font-size:20px;font-weight:700;color:#111827;}"
        "QLabel#AiStatus{background:#FEF2F2;color:#EF4444;border-radius:12px;padding:4px 12px;font-weight:600;font-size:12px;}"
        "QFrame#aiSidebarCard{background:#F9FAFB;border:1px solid #E5E7EB;border-radius:8px;}"
        "QLabel#aiCardTitle{font-size:14px;font-weight:600;color:#6B7280;}"
        "QFrame#aiResultPanel{background:#FFFFFF;border:1px solid #E5E7EB;border-radius:8px;}"
        "QFrame#aiInputBar{background:#FFFFFF;border:1px solid #D1D5DB;border-radius:14px;}"
        "QLineEdit,QComboBox{border:1px solid #D1D5DB;border-radius:6px;padding:6px 10px;background:#FFFFFF;color:#111827;}"
        "QLineEdit:focus,QComboBox:focus{border:1px solid #0F6CBD;}"
        "QTextEdit#ChatInput{border:none;background:#FFFFFF;font-size:14px;color:#111827;}"
        "QTextEdit#ChatInput:focus{border:none;}"
        "QTextBrowser#AiChatHistory{border:none;background:#FFFFFF;font-size:14px;color:#111827;}"
        "QTextEdit#AiEvidence{border:1px solid #E5E7EB;border-radius:6px;background:#FFFFFF;font-family:Consolas,monospace;font-size:12px;color:#374151;}"
        "QPushButton{border:1px solid #D1D5DB;border-radius:6px;padding:6px 12px;background:#FFFFFF;color:#111827;}"
        "QPushButton:hover{background:#F3F4F6;}"
        "QPushButton#aiPrimaryButton{background:#0F6CBD;color:#FFFFFF;border:1px solid #0F6CBD;font-weight:600;}"
        "QPushButton#aiPrimaryButton:hover{background:#0B5CAD;}"
        "QPushButton#aiSendButton{background:#0F6CBD;color:#FFFFFF;border:1px solid #0F6CBD;border-radius:18px;font-weight:700;min-width:38px;min-height:32px;padding:4px 10px;}"
        "QPushButton#aiSendButton:hover{background:#0B5CAD;}"
    );
    auto* mainLayout = new QVBoxLayout(page);
    mainLayout->setContentsMargins(24, 18, 24, 24);
    mainLayout->setSpacing(16);

    auto* header = new QFrame(page);
    header->setObjectName("aiHeader");
    auto* headerLayout = new QHBoxLayout(header);
    headerLayout->setContentsMargins(0, 0, 0, 12);
    auto* title = new QLabel("AI Analysis", header);
    title->setObjectName("aiTitle");
    m_aiStatusLabel = new QLabel("AI service not configured", header);
    m_aiStatusLabel->setObjectName("AiStatus");
    headerLayout->addWidget(title);
    headerLayout->addStretch();
    headerLayout->addWidget(m_aiStatusLabel);
    mainLayout->addWidget(header);

    auto* contentLayout = new QHBoxLayout();
    contentLayout->setContentsMargins(0, 0, 0, 0);
    contentLayout->setSpacing(16);

    auto* sidebar = new QWidget(page);
    m_aiSidebarWidget = sidebar;
    sidebar->setMaximumWidth(380);
    sidebar->setMinimumWidth(320);
    auto* sidebarLayout = new QVBoxLayout(sidebar);
    sidebarLayout->setContentsMargins(0, 0, 0, 0);
    sidebarLayout->setSpacing(16);

    auto* contextCard = new QFrame(sidebar);
    contextCard->setObjectName("aiSidebarCard");
    auto* contextLayout = new QVBoxLayout(contextCard);
    contextLayout->setContentsMargins(14, 14, 14, 14);
    contextLayout->setSpacing(10);
    auto* contextTitle = new QLabel("AI Context", contextCard);
    contextTitle->setObjectName("aiCardTitle");
    m_aiContextPreview = new QTextEdit(contextCard);
    m_aiContextPreview->setObjectName("AiEvidence");
    m_aiContextPreview->setReadOnly(true);
    m_aiContextPreview->setPlaceholderText("AI Context preview is generated on demand.");
    contextLayout->addWidget(contextTitle);
    contextLayout->addWidget(m_aiContextPreview, 1);
    sidebarLayout->addWidget(contextCard, 2);

    auto* configCard = new QFrame(sidebar);
    configCard->setObjectName("aiSidebarCard");
    auto* configRoot = new QVBoxLayout(configCard);
    configRoot->setContentsMargins(14, 14, 14, 14);
    configRoot->setSpacing(10);
    auto* configTitle = new QLabel("Provider Configuration", configCard);
    configTitle->setObjectName("aiCardTitle");
    auto* configLayout = new QGridLayout();
    configLayout->setHorizontalSpacing(10);
    configLayout->setVerticalSpacing(10);
    configRoot->addWidget(configTitle);
    configRoot->addLayout(configLayout);

    m_aiProviderCombo = new QComboBox(configCard);
    m_aiProviderCombo->setEditable(true);
    m_aiProviderCombo->setInsertPolicy(QComboBox::NoInsert);
    m_aiProviderCombo->setPlaceholderText("Provider name");
    connect(m_aiProviderCombo, &QComboBox::currentIndexChanged, this, &RTSPAnalysisPage::onAiProviderSelectionChanged);

    m_aiBaseUrlInput = new QLineEdit(configCard);
    m_aiBaseUrlInput->setPlaceholderText("https://api.example.com/v1");
    m_aiModelCombo = new QComboBox(configCard);
    m_aiModelCombo->setEditable(true);
    m_aiModelCombo->setInsertPolicy(QComboBox::NoInsert);
    m_aiModelCombo->setPlaceholderText("model");
    m_aiRefreshModelsBtn = new QPushButton("Refresh", configCard);
    m_aiRefreshModelsBtn->setToolTip("Fetch models from the provider /v1/models endpoint.");
    m_aiApiKeyInput = new QLineEdit(configCard);
    m_aiApiKeyInput->setEchoMode(QLineEdit::Password);
    m_aiApiKeyInput->setPlaceholderText("API key");
    m_aiTimeoutInput = new QLineEdit(configCard);
    m_aiTimeoutInput->setPlaceholderText("15000");
    m_aiTemperatureInput = new QLineEdit(configCard);
    m_aiTemperatureInput->setPlaceholderText("0.2");

    configLayout->addWidget(new QLabel("Provider", configCard), 0, 0);
    configLayout->addWidget(m_aiProviderCombo, 0, 1, 1, 3);
    configLayout->addWidget(new QLabel("Base URL", configCard), 1, 0);
    configLayout->addWidget(m_aiBaseUrlInput, 1, 1, 1, 3);
    configLayout->addWidget(new QLabel("Model", configCard), 2, 0);
    configLayout->addWidget(m_aiModelCombo, 2, 1, 1, 2);
    configLayout->addWidget(m_aiRefreshModelsBtn, 2, 3);
    configLayout->addWidget(new QLabel("API Key", configCard), 3, 0);
    configLayout->addWidget(m_aiApiKeyInput, 3, 1, 1, 3);
    configLayout->addWidget(new QLabel("Timeout", configCard), 4, 0);
    configLayout->addWidget(m_aiTimeoutInput, 4, 1);
    configLayout->addWidget(new QLabel("Temp", configCard), 4, 2);
    configLayout->addWidget(m_aiTemperatureInput, 4, 3);

    auto* configActions = new QHBoxLayout();
    m_aiSaveConfigBtn = new QPushButton("Save", configCard);
    m_aiDeleteConfigBtn = new QPushButton("Delete", configCard);
    m_aiTestConnectionBtn = new QPushButton("Test Connection", configCard);
    connect(m_aiSaveConfigBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiSaveConfig);
    connect(m_aiDeleteConfigBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiDeleteConfig);
    connect(m_aiTestConnectionBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiTestConnection);
    connect(m_aiRefreshModelsBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiRefreshModels);
    configActions->addWidget(m_aiSaveConfigBtn);
    configActions->addWidget(m_aiDeleteConfigBtn);
    configActions->addWidget(m_aiTestConnectionBtn);
    configActions->addStretch();
    configLayout->addLayout(configActions, 5, 0, 1, 4);
    sidebarLayout->addWidget(configCard, 0);
    contentLayout->addWidget(sidebar, 0);

    auto* mainArea = new QWidget(page);
    auto* mainAreaLayout = new QVBoxLayout(mainArea);
    mainAreaLayout->setContentsMargins(0, 0, 0, 0);
    mainAreaLayout->setSpacing(16);

    auto* resultPanel = new QFrame(mainArea);
    resultPanel->setObjectName("aiResultPanel");
    auto* resultLayout = new QVBoxLayout(resultPanel);
    resultLayout->setContentsMargins(18, 14, 18, 18);
    resultLayout->setSpacing(10);
    auto* resultHeader = new QHBoxLayout();
    auto* resultTitle = new QLabel("Chat History", resultPanel);
    resultTitle->setObjectName("aiCardTitle");
    m_aiExportChatBtn = new QPushButton("Export Chat History", resultPanel);
    m_aiClearChatBtn = new QPushButton("Clear", resultPanel);
    connect(m_aiExportChatBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiExportChatHistory);
    connect(m_aiClearChatBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiClearChatHistory);
    resultHeader->addWidget(resultTitle);
    resultHeader->addStretch();
    resultHeader->addWidget(m_aiExportChatBtn);
    resultHeader->addWidget(m_aiClearChatBtn);
    resultLayout->addLayout(resultHeader);
    m_aiResultView = new QTextBrowser(resultPanel);
    m_aiResultView->setObjectName("AiChatHistory");
    m_aiResultView->setReadOnly(true);
    m_aiResultView->setOpenExternalLinks(true);
    resultLayout->addWidget(m_aiResultView, 1);
    mainAreaLayout->addWidget(resultPanel, 1);

    auto* inputBar = new QFrame(mainArea);
    inputBar->setObjectName("aiInputBar");
    auto* inputLayout = new QVBoxLayout(inputBar);
    inputLayout->setContentsMargins(14, 12, 14, 12);
    inputLayout->setSpacing(8);
    m_aiQuestionInput = new QTextEdit(inputBar);
    m_aiQuestionInput->setObjectName("ChatInput");
    m_aiQuestionInput->setPlaceholderText("Ask about the current diagnostic session.");
    m_aiQuestionInput->setMaximumHeight(96);
    m_aiQuestionInput->installEventFilter(this);
    inputLayout->addWidget(m_aiQuestionInput);

    auto* taskActions = new QHBoxLayout();
    m_aiRunBtn = new QPushButton("Send", inputBar);
    m_aiRunBtn->setObjectName("aiSendButton");
    m_aiCopyContextBtn = new QPushButton("Copy Context", inputBar);
    m_aiExportContextBtn = new QPushButton("Export Context", inputBar);
    connect(m_aiRunBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiRunAnalysis);
    connect(m_aiCopyContextBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiCopyContext);
    connect(m_aiExportContextBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiExportContext);
    taskActions->addStretch();
    taskActions->addWidget(m_aiCopyContextBtn);
    taskActions->addWidget(m_aiExportContextBtn);
    taskActions->addWidget(m_aiRunBtn);
    inputLayout->addLayout(taskActions);
    mainAreaLayout->addWidget(inputBar, 0);

    contentLayout->addWidget(mainArea, 1);
    mainLayout->addLayout(contentLayout, 1);

    scrollArea->setWidget(page);
    m_aiAnalysisWidget = scrollArea;
    loadAiChatHistory();
    renderAiChatHistory();
}

} // namespace nccs
