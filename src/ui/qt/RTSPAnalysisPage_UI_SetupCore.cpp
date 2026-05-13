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

    m_tabRegistry = {
        {m_dashboardWidget, "Dashboard", 1, nullptr, true},
        {m_scoreDashboardWidget, "Assessment", 2, nullptr, true},
        {m_naluTimelineWidget, "GOP Analysis", 3, m_enableGopCheck, false},
        {m_deepDiagnosisWidget, "Deep Diagnosis", 4, m_enableExpertCheck, false},
        {m_sequenceDiagramWidget, "Sequence Diagram", 5, m_enablePerformanceCheck, false},
        {m_signalingViewWidget, "Signaling", 6, m_enableSignalingCheck, false},
        {m_qosChartsWidget, "QoS", 7, m_enableQosCheck, false},
        {m_sdpTranslationWidget, "SDP Translation", 8, m_enableSdpCheck, false},
    };

    m_analysisTabs->clear();
    updateTabVisibility();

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

    auto* sourceLabel = new QLabel("RTSP Source", m_controlPanel);
    sourceLabel->setObjectName("controlCaption");
    sourceLabel->setMinimumWidth(88);

    m_urlInput = new QLineEdit(m_controlPanel);
    m_urlInput->setPlaceholderText("rtsp://example.com/stream");
    m_urlInput->setClearButtonEnabled(true);
    m_urlInput->setMinimumWidth(0);
    m_urlInput->setMinimumHeight(40);
    m_urlInput->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    auto* networkLabel = new QLabel("Capture NIC", m_controlPanel);
    networkLabel->setObjectName("controlCaption");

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
    m_interfaceCombo->setMinimumWidth(220);
    m_interfaceCombo->setMinimumHeight(40);
    m_interfaceCombo->setMaximumWidth(420);
    m_interfaceCombo->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    m_playButton = new QPushButton("Start Analysis", m_controlPanel);
    m_playButton->setObjectName("playButton");
    m_playButton->setMinimumHeight(40);
    m_playButton->setMinimumWidth(152);
    m_pauseButton = new QPushButton("Stop", m_controlPanel);
    m_pauseButton->setObjectName("pauseButton");
    m_pauseButton->setMinimumHeight(40);
    m_pauseButton->setMinimumWidth(100);
    connect(m_playButton, &QPushButton::clicked, this, &RTSPAnalysisPage::onPlayClicked);
    connect(m_pauseButton, &QPushButton::clicked, this, &RTSPAnalysisPage::onPauseClicked);

    auto* liveTag = new QLabel("Live Status", m_controlPanel);
    liveTag->setObjectName("controlCaption");

    m_statusLabel = new QLabel("Idle", m_controlPanel);
    m_statusLabel->setObjectName("statusBadge");
    m_statusLabel->setMinimumWidth(140);

    auto* controlsGrid = new QGridLayout();
    controlsGrid->setContentsMargins(0, 0, 0, 0);
    controlsGrid->setHorizontalSpacing(12);
    controlsGrid->setVerticalSpacing(10);
    controlsGrid->setColumnStretch(1, 1);
    controlsGrid->setColumnStretch(3, 1);
    controlsGrid->setColumnStretch(8, 1);

    controlsGrid->addWidget(sourceLabel, 0, 0);
    controlsGrid->addWidget(m_urlInput, 0, 1, 1, 8);
    controlsGrid->addWidget(networkLabel, 1, 0);
    controlsGrid->addWidget(m_interfaceCombo, 1, 1, 1, 2);
    controlsGrid->addWidget(m_playButton, 1, 3);
    controlsGrid->addWidget(m_pauseButton, 1, 4);
    controlsGrid->addWidget(liveTag, 1, 5);
    controlsGrid->addWidget(m_statusLabel, 1, 6, 1, 3);

    rootLayout->addLayout(controlsGrid);

    auto* metricsRow = new QHBoxLayout();
    metricsRow->setContentsMargins(0, 0, 0, 0);
    metricsRow->setSpacing(10);

    m_ppsValLabel = new QLabel("0.0", m_controlPanel);
    m_bitrateValLabel = new QLabel("0.0", m_controlPanel);
    m_lossValLabel = new QLabel("0.0", m_controlPanel);
    m_jitterValLabel = new QLabel("0.0", m_controlPanel);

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

    addMetricPill("PPS", m_ppsValLabel);
    addMetricPill("Bitrate", m_bitrateValLabel);
    addMetricPill("Loss", m_lossValLabel);
    addMetricPill("Jitter", m_jitterValLabel);
    metricsRow->addStretch();

    rootLayout->addLayout(metricsRow);
    m_controlPanel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);
    m_controlPanel->setMinimumHeight(0);
    m_controlPanel->adjustSize();
}

} // namespace nccs
