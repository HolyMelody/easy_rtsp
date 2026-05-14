#include "RTSPAnalysisPage.h"

#include <QComboBox>
#include <QFrame>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QSplitter>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QDebug>

#include "ui/qt/VideoRenderWidget.h"

namespace nccs {

void RTSPAnalysisPage::setupUi()
{
    auto* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(0);

    setupControlBar();
    mainLayout->addWidget(m_controlPanel);

    m_mainSplitter = new QSplitter(Qt::Horizontal, this);
    m_mainSplitter->setHandleWidth(6);
    m_mainSplitter->setChildrenCollapsible(true);

    setupVideoArea();
    setupAnalysisArea();

    if (m_videoContainer) {
        m_videoContainer->setMinimumWidth(220);
        m_mainSplitter->addWidget(m_videoContainer);
    }
    if (m_analysisTabs) {
        m_analysisTabs->setMinimumWidth(320);
        m_mainSplitter->addWidget(m_analysisTabs);
    }

    m_mainSplitter->setStretchFactor(0, 1);
    m_mainSplitter->setStretchFactor(1, 1);
    m_mainSplitter->setSizes({900, 900});
    mainLayout->addWidget(m_mainSplitter, 1);
}

void RTSPAnalysisPage::setupVideoArea()
{
    auto* group = new QGroupBox("Video Playback", this);
    auto* layout = new QVBoxLayout(group);
    layout->setContentsMargins(16, 16, 16, 16);

    auto* videoFrame = new QFrame(group);
    videoFrame->setStyleSheet("background:#000;border:none;");
    auto* frameLayout = new QVBoxLayout(videoFrame);
    frameLayout->setContentsMargins(0, 0, 0, 0);

    m_videoWidget = new VideoRenderWidget(videoFrame, 0);
    m_videoWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    frameLayout->addWidget(m_videoWidget);

    layout->addWidget(videoFrame, 1);
    m_videoContainer = group;
}

void RTSPAnalysisPage::setupAnalysisArea()
{
    m_analysisTabs = new QTabWidget(this);
    connect(m_analysisTabs, &QTabWidget::currentChanged, this, &RTSPAnalysisPage::onNaluTabChanged);

    setupDashboardPage();
    setupSequenceDiagramArea();
    setupSignalingView();
    setupSDPTranslationView();
    setupQoSCharts();
    setupScoreDashboard();
    setupNaluTimelineArea();
    setupDeepDiagnosisArea();
    setupAiAnalysisArea();

    m_tabRegistry = {
        {m_dashboardWidget, "Dashboard", 1, nullptr, true},
        {m_scoreDashboardWidget, "Assessment", 2, nullptr, true},
        {m_naluTimelineWidget, "GOP Analysis", 3, m_enableGopCheck, false},
        {m_deepDiagnosisWidget, "Deep Diagnosis", 4, m_enableExpertCheck, false},
        {m_aiAnalysisWidget, "AI Analysis", 5, m_enableAiCheck, false},
        {m_sequenceDiagramWidget, "Sequence Diagram", 6, m_enablePerformanceCheck, false},
        {m_signalingViewWidget, "Signaling", 7, m_enableSignalingCheck, false},
        {m_qosChartsWidget, "QoS", 8, m_enableQosCheck, false},
        {m_sdpTranslationWidget, "SDP Translation", 9, m_enableSdpCheck, false},
    };

    m_analysisTabs->clear();
    updateTabVisibility();

    // Startup safety net: never allow an empty tab container.
    if (m_analysisTabs->count() == 0) {
        qWarning() << "[RTSPAnalysisPage] Tab registry produced 0 visible tabs, applying fallback.";
        for (const auto& info : m_tabRegistry) {
            if (!info.widget) {
                qWarning() << "[RTSPAnalysisPage] Skip null tab widget for" << info.name;
                continue;
            }
            const bool shouldAdd = info.isStatic || (info.controller && info.controller->isChecked());
            if (!shouldAdd) {
                continue;
            }
            m_analysisTabs->addTab(info.widget, info.name);
        }
    }

    connect(m_analysisTabs, &QTabWidget::currentChanged, this, [this](int index) {
        if (!m_analysisTabs || !m_packetTableView || !m_expertModel) {
            return;
        }
        if (m_analysisTabs->tabText(index) != "Deep Diagnosis") {
            return;
        }
        m_expertModel->forceRefresh();
        m_packetTableView->reset();
        m_packetTableView->viewport()->update();
    });
}

void RTSPAnalysisPage::setupControlBar()
{
    m_controlPanel = new QWidget(this);
    m_controlPanel->setObjectName("controlPanel");
    auto* rootLayout = new QVBoxLayout(m_controlPanel);
    rootLayout->setContentsMargins(18, 14, 18, 14);
    rootLayout->setSpacing(10);
    rootLayout->setSizeConstraint(QLayout::SetMinimumSize);

    auto* sourceLabel = new QLabel("RTSP Source", m_controlPanel);
    sourceLabel->setObjectName("controlCaption");
    sourceLabel->setMinimumWidth(92);

    auto* historyLabel = new QLabel("Recent", m_controlPanel);
    historyLabel->setObjectName("controlCaption");
    historyLabel->setMinimumWidth(92);

    m_urlInput = new QLineEdit(m_controlPanel);
    m_urlInput->setPlaceholderText("rtsp://example.com/stream");
    m_urlInput->setClearButtonEnabled(true);
    m_urlInput->setMinimumWidth(0);
    m_urlInput->setMinimumHeight(40);
    m_urlInput->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    m_rtspHistoryCombo = new QComboBox(m_controlPanel);
    m_rtspHistoryCombo->setMinimumWidth(180);
    m_rtspHistoryCombo->setMinimumHeight(40);
    m_rtspHistoryCombo->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    connect(m_rtspHistoryCombo, &QComboBox::currentIndexChanged, this, &RTSPAnalysisPage::onRtspHistorySelected);

    m_rtspHistoryClearBtn = new QPushButton("Clear", m_controlPanel);
    m_rtspHistoryClearBtn->setMinimumHeight(40);
    m_rtspHistoryClearBtn->setMinimumWidth(68);
    connect(m_rtspHistoryClearBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onRtspHistoryClearRequested);

    auto* networkLabel = new QLabel("Capture NIC", m_controlPanel);
    networkLabel->setObjectName("controlCaption");
    networkLabel->setMinimumWidth(92);

    m_interfaceCombo = new QComboBox(m_controlPanel);
    m_interfaceCombo->addItem("AUTO", "AUTO");
    const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface& iface : interfaces) {
        if (iface.flags().testFlag(QNetworkInterface::IsLoopBack)) {
            continue;
        }

        QString displayName = iface.humanReadableName();
        if (displayName.isEmpty()) {
            displayName = iface.name();
        }

        QString ipString;
        const QList<QNetworkAddressEntry> entries = iface.addressEntries();
        for (const auto& entry : entries) {
            if (entry.ip().protocol() == QAbstractSocket::IPv4Protocol) {
                const QString ip = entry.ip().toString();
                if (!ip.startsWith("169.254.")) {
                    ipString = ip;
                    break;
                }
            }
        }

        const QString label = ipString.isEmpty()
            ? displayName
            : QString("%1 (%2)").arg(displayName, ipString);
        m_interfaceCombo->addItem(label, iface.name());
    }
    m_interfaceCombo->setMinimumWidth(160);
    m_interfaceCombo->setMinimumHeight(40);
    m_interfaceCombo->setMaximumWidth(300);
    m_interfaceCombo->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);

    m_playButton = new QPushButton("Start Analysis", m_controlPanel);
    m_playButton->setObjectName("playButton");
    m_playButton->setMinimumHeight(40);
    m_playButton->setMinimumWidth(116);
    m_playButton->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    m_pauseButton = new QPushButton("Stop", m_controlPanel);
    m_pauseButton->setObjectName("pauseButton");
    m_pauseButton->setMinimumHeight(40);
    m_pauseButton->setMinimumWidth(74);
    m_pauseButton->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    connect(m_playButton, &QPushButton::clicked, this, &RTSPAnalysisPage::onPlayClicked);
    connect(m_pauseButton, &QPushButton::clicked, this, &RTSPAnalysisPage::onPauseClicked);

    m_aiImmersiveChatBtn = new QPushButton("Immersive", m_controlPanel);
    m_aiImmersiveChatBtn->setMinimumHeight(40);
    m_aiImmersiveChatBtn->setMinimumWidth(104);
    m_aiImmersiveChatBtn->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
    m_aiImmersiveChatBtn->setToolTip("Enter a focused AI workspace while keeping AI context and provider settings visible.");
    connect(m_aiImmersiveChatBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onAiToggleImmersiveChat);

    auto* liveTag = new QLabel("Live Status", m_controlPanel);
    liveTag->setObjectName("controlCaption");

    m_statusLabel = new QLabel("Idle", m_controlPanel);
    m_statusLabel->setObjectName("statusBadge");
    m_statusLabel->setMinimumWidth(108);
    m_statusLabel->setMaximumWidth(210);
    m_statusLabel->setWordWrap(false);
    m_statusLabel->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);

    auto* controlsGrid = new QGridLayout();
    controlsGrid->setContentsMargins(0, 0, 0, 0);
    controlsGrid->setHorizontalSpacing(12);
    controlsGrid->setVerticalSpacing(8);
    controlsGrid->addWidget(sourceLabel, 0, 0);
    controlsGrid->addWidget(m_urlInput, 0, 1, 1, 6);
    controlsGrid->addWidget(historyLabel, 1, 0);
    controlsGrid->addWidget(m_rtspHistoryCombo, 1, 1, 1, 3);
    controlsGrid->addWidget(m_rtspHistoryClearBtn, 1, 4);
    controlsGrid->addWidget(networkLabel, 2, 0);
    controlsGrid->addWidget(m_interfaceCombo, 2, 1, 1, 2);
    controlsGrid->addWidget(m_playButton, 2, 3);
    controlsGrid->addWidget(m_pauseButton, 2, 4);
    controlsGrid->addWidget(liveTag, 2, 5);
    controlsGrid->addWidget(m_statusLabel, 2, 6);
    controlsGrid->addWidget(m_aiImmersiveChatBtn, 2, 7);
    controlsGrid->setColumnStretch(1, 1);
    controlsGrid->setColumnStretch(2, 1);
    controlsGrid->setColumnMinimumWidth(3, 124);
    controlsGrid->setColumnMinimumWidth(4, 80);
    controlsGrid->setColumnMinimumWidth(7, 112);

    rootLayout->addLayout(controlsGrid);

    auto* metricsRow = new QHBoxLayout();
    metricsRow->setContentsMargins(0, 0, 0, 0);
    metricsRow->setSpacing(10);

    m_ppsValLabel = new QLabel("0.0", m_controlPanel);
    m_bitrateValLabel = new QLabel("0.0", m_controlPanel);
    m_lossValLabel = new QLabel("0.0", m_controlPanel);
    m_jitterValLabel = new QLabel("0.0", m_controlPanel);
    m_sessionRuntimeLabel = new QLabel("--:--", m_controlPanel);

    auto addMetricPill = [&](const QString& labelText, QLabel* valueLabel) {
        auto* pill = new QFrame(m_controlPanel);
        pill->setObjectName("metricPill");
        auto* pillLayout = new QHBoxLayout(pill);
        pillLayout->setContentsMargins(10, 6, 10, 6);
        pillLayout->setSpacing(6);

        auto* keyLabel = new QLabel(labelText, pill);
        keyLabel->setObjectName("metricKey");
        valueLabel->setObjectName("metricValue");

        pillLayout->addWidget(keyLabel);
        pillLayout->addWidget(valueLabel);
        metricsRow->addWidget(pill);
    };

    addMetricPill("Runtime", m_sessionRuntimeLabel);
    metricsRow->addStretch();

    rootLayout->addLayout(metricsRow);
    m_controlPanel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    m_controlPanel->setMinimumHeight(qMax(190, rootLayout->sizeHint().height()));
    m_controlPanel->updateGeometry();
}

} // namespace nccs
