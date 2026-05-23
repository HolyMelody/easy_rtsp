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
#include "ui/qt/DiagnosticTimelineWidget.h"
#include "ui/qt/UiTheme.h"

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
    videoFrame->setStyleSheet("background:#F8FAFC;border:none;");
    auto* frameLayout = new QVBoxLayout(videoFrame);
    frameLayout->setContentsMargins(0, 0, 0, 0);

    m_videoWidget = new VideoRenderWidget(videoFrame, 0);
    m_videoWidget->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    frameLayout->addWidget(m_videoWidget);

    layout->addWidget(videoFrame, 1);
    m_videoContainer = group;
}

void RTSPAnalysisPage::registerAnalysisTab(const QString& id,
                                           const QString& title,
                                           QWidget* widget,
                                           int priority,
                                           QCheckBox* controller,
                                           bool visible,
                                           TabRefreshCallback refreshCallback)
{
    m_tabRegistry.append({id, title, widget, priority, controller, visible, refreshCallback});
}

const RTSPAnalysisPage::TabDescriptor* RTSPAnalysisPage::tabDescriptorForWidget(QWidget* widget) const
{
    if (!widget) {
        return nullptr;
    }

    for (const auto& tab : m_tabRegistry) {
        if (tab.widget == widget) {
            return &tab;
        }
    }
    return nullptr;
}

void RTSPAnalysisPage::setupAnalysisArea()
{
    m_analysisTabs = new QTabWidget(this);
    m_analysisTabs->setUsesScrollButtons(true);
    m_analysisTabs->setElideMode(Qt::ElideNone);
    m_analysisTabs->setMovable(true);
    m_analysisTabs->setDocumentMode(true);
    m_analysisTabs->setStyleSheet(nccs::theme::modernTabWidgetStyle());
    connect(m_analysisTabs, &QTabWidget::currentChanged, this, &RTSPAnalysisPage::onNaluTabChanged);
    setupDashboardPage();
    setupSequenceDiagramArea();
    setupSignalingView();
    setupSDPTranslationView();
    setupQoSCharts();
    setupScoreDashboard();
    setupNaluTimelineArea();
    setupDiagnosticTimelineArea();
    m_rtpInventoryWidget = new RtpStreamInventoryWidget(m_analysisTabs);
    m_rtpInventoryWidget->hide();
    setupDeepDiagnosisArea();
    setupAudioAnalysisArea();
    setupAiAnalysisArea();

    m_tabRegistry.clear();
    registerAnalysisTab("dashboard", "Dashboard", m_dashboardWidget, 1, nullptr, true);
    registerAnalysisTab("assessment", "Assessment", m_scoreDashboardWidget, 2, nullptr, true);
    registerAnalysisTab("gop-analysis", "GOP Analysis", m_naluTimelineWidget, 3, m_enableGopCheck, false,
                        &RTSPAnalysisPage::refreshGopAnalysisTab);
    registerAnalysisTab("forensic-timeline", "Forensic Timeline", m_diagnosticTimelineWidget, 10, m_enableDiagnosticTimelineCheck, false,
                        &RTSPAnalysisPage::refreshDiagnosticTimelineTab);
    registerAnalysisTab("rtp-inventory", "RTP Inventory", m_rtpInventoryWidget, 4, m_enableRtpInventoryCheck, false,
                        &RTSPAnalysisPage::refreshRtpInventoryTab);
    registerAnalysisTab("audio-analysis", "Audio Analysis", m_audioAnalysisWidget, 4, m_enableAudioCheck, false);
    registerAnalysisTab("deep-diagnosis", "Deep Diagnosis", m_deepDiagnosisWidget, 4, m_enableExpertCheck, false,
                        &RTSPAnalysisPage::refreshDeepDiagnosisTab);
    registerAnalysisTab("ai-analysis", "AI Analysis", m_aiAnalysisWidget, 5, m_enableAiCheck, false,
                        &RTSPAnalysisPage::refreshAiAnalysisTab);
    registerAnalysisTab("sequence-diagram", "Sequence Diagram", m_sequenceDiagramWidget, 6, m_enablePerformanceCheck, false,
                        &RTSPAnalysisPage::refreshSequenceDiagramTab);
    registerAnalysisTab("signaling", "Signaling", m_signalingViewWidget, 7, m_enableSignalingCheck, false);
    registerAnalysisTab("qos", "QoS", m_qosChartsWidget, 8, m_enableQosCheck, false);
    registerAnalysisTab("sdp-translation", "SDP Translation", m_sdpTranslationWidget, 9, m_enableSdpCheck, false);

    m_analysisTabs->clear();
    updateTabVisibility();

    // Startup safety net: never allow an empty tab container.
    if (m_analysisTabs->count() == 0) {
        qWarning() << "[RTSPAnalysisPage] Tab registry produced 0 visible tabs, applying fallback.";
        for (const auto& info : m_tabRegistry) {
            if (!info.widget) {
                qWarning() << "[RTSPAnalysisPage] Skip null tab widget for" << info.title;
                continue;
            }
            const bool shouldAdd = info.visible || (info.controller && info.controller->isChecked());
            if (!shouldAdd) {
                continue;
            }
            m_analysisTabs->addTab(info.widget, info.title);
        }
    }

}

void RTSPAnalysisPage::setupDiagnosticTimelineArea()
{
    m_diagnosticTimelineWidget = new DiagnosticTimelineWidget(m_analysisTabs);
    m_diagnosticTimelineWidget->hide();
}

void RTSPAnalysisPage::setupAudioAnalysisArea()
{
    m_audioAnalysisWidget = new AudioAnalysisWidget(m_analysisTabs);
    m_audioAnalysisWidget->hide();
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
    m_rtspHistoryCombo->setMaximumWidth(360);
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
    m_interfaceCombo->setMaximumWidth(320);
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

    auto* liveTag = new QLabel("Frontend", m_controlPanel);
    liveTag->setObjectName("controlCaption");
    auto* backendTag = new QLabel("Backend Probe", m_controlPanel);
    backendTag->setObjectName("controlCaption");

    m_statusLabel = new QLabel("Idle", m_controlPanel);
    m_statusLabel->setObjectName("statusBadge");
    m_statusLabel->setMinimumWidth(112);
    m_statusLabel->setMaximumWidth(220);
    m_statusLabel->setWordWrap(false);
    m_statusLabel->setAlignment(Qt::AlignCenter);
    m_statusLabel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);
    m_probeInlineSummaryLabel = new QLabel("Waiting for probe data", m_controlPanel);
    m_probeInlineSummaryLabel->setObjectName("metricKey");
    m_probeInlineSummaryLabel->setMinimumWidth(220);
    m_probeInlineSummaryLabel->setMaximumWidth(360);
    m_probeInlineSummaryLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    m_probeInlineSummaryLabel->setWordWrap(false);
    m_probeInlineSummaryLabel->setToolTip("Backend probe summary");

    auto* mainRow = new QHBoxLayout();
    mainRow->setContentsMargins(0, 0, 0, 0);
    mainRow->setSpacing(12);
    mainRow->addWidget(sourceLabel);
    mainRow->addWidget(m_urlInput, 1);
    mainRow->addWidget(m_playButton);
    mainRow->addWidget(m_pauseButton);
    rootLayout->addLayout(mainRow);

    auto* settingsRow = new QHBoxLayout();
    settingsRow->setContentsMargins(0, 0, 0, 0);
    settingsRow->setSpacing(12);
    settingsRow->addWidget(historyLabel);
    settingsRow->addWidget(m_rtspHistoryCombo, 0);
    settingsRow->addWidget(m_rtspHistoryClearBtn);
    settingsRow->addSpacing(20);
    settingsRow->addWidget(networkLabel);
    settingsRow->addWidget(m_interfaceCombo, 0);
    settingsRow->addWidget(m_aiImmersiveChatBtn);
    settingsRow->addStretch();
    settingsRow->addWidget(liveTag);
    settingsRow->addWidget(m_statusLabel);
    settingsRow->addSpacing(10);
    settingsRow->addWidget(backendTag);
    settingsRow->addWidget(m_probeInlineSummaryLabel);
    rootLayout->addLayout(settingsRow);

    auto* metricsRow = new QHBoxLayout();
    metricsRow->setContentsMargins(0, 0, 0, 0);
    metricsRow->setSpacing(10);

    m_ppsValLabel = new QLabel("0.0", m_controlPanel);
    m_bitrateValLabel = new QLabel("0.0", m_controlPanel);
    m_lossValLabel = new QLabel("0.0", m_controlPanel);
    m_jitterValLabel = new QLabel("0.0", m_controlPanel);
    m_sessionRuntimeLabel = new QLabel("--:--", m_controlPanel);

    auto addMetricPill = [&](const QString& labelText, QLabel* valueLabel, int minWidth = 132, int maxWidth = 168) {
        auto* pill = new QFrame(m_controlPanel);
        pill->setObjectName("metricPill");
        pill->setMinimumWidth(minWidth);
        pill->setMaximumWidth(maxWidth);
        auto* pillLayout = new QHBoxLayout(pill);
        pillLayout->setContentsMargins(12, 6, 12, 6);
        pillLayout->setSpacing(8);

        auto* keyLabel = new QLabel(labelText, pill);
        keyLabel->setObjectName("metricKey");
        keyLabel->setMinimumWidth(48);
        valueLabel->setObjectName("metricValue");
        valueLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        valueLabel->setMinimumWidth(52);

        pillLayout->addWidget(keyLabel);
        pillLayout->addStretch();
        pillLayout->addWidget(valueLabel, 0, Qt::AlignRight);
        metricsRow->addWidget(pill);
    };

    addMetricPill("Runtime", m_sessionRuntimeLabel);
    addMetricPill("Loss", m_lossValLabel);
    addMetricPill("Bitrate", m_bitrateValLabel);
    addMetricPill("Jitter", m_jitterValLabel);
    metricsRow->addStretch();

    rootLayout->addLayout(metricsRow);
    m_controlPanel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    m_controlPanel->setMinimumHeight(qMax(190, rootLayout->sizeHint().height()));
    m_controlPanel->updateGeometry();
}

} // namespace nccs
