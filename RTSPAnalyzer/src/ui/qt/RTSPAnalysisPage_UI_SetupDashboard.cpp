#include "RTSPAnalysisPage.h"

#include <QCheckBox>
#include <QClipboard>
#include <QFrame>
#include <QGroupBox>
#include <QGuiApplication>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QSplitter>
#include <QTextEdit>
#include <QTime>
#include <QVBoxLayout>

#include "ui/qt/SequenceDiagramWidget.h"
#include "ui/qt/UiTheme.h"

namespace nccs {

void RTSPAnalysisPage::setupDashboardPage()
{
    auto* scrollArea = new QScrollArea(m_analysisTabs);
    scrollArea->hide();
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setStyleSheet("QScrollArea{background:transparent;border:none;} QScrollArea > QWidget > QWidget{background:transparent;}");

    auto* contentWidget = new QWidget(scrollArea);
    auto* layout = new QVBoxLayout(contentWidget);
    layout->setContentsMargins(18, 18, 18, 18);
    layout->setSpacing(16);

    contentWidget->setStyleSheet(
        "QWidget{background:#F8FAFC;}"
        "QFrame#dashboardCard{background:#FFFFFF;border:1px solid #E2E8F0;border-radius:16px;}"
        "QLabel#dashboardCardTitle{color:#0F172A;font-size:14px;font-weight:800;}"
        "QLabel#dashboardCardHint{color:#64748B;font-size:12px;}"
        "QCheckBox{color:#334155;font-size:13px;font-weight:600;}"
        "QTextEdit#dashboardLog{background:#FFFFFF;color:#0F172A;border:1px solid #D0D7E2;border-radius:12px;padding:8px;font-family:Consolas,'Fira Code',monospace;}"
        "QPushButton{border-radius:10px;padding:8px 14px;min-height:34px;}"
    );

    auto* envGroup = new QFrame(contentWidget);
    envGroup->setObjectName("dashboardCard");
    auto* envLayout = new QGridLayout(envGroup);
    envLayout->setContentsMargins(16, 16, 16, 16);
    envLayout->setHorizontalSpacing(14);
    envLayout->setVerticalSpacing(10);
    auto* envTitle = new QLabel("Environment", envGroup);
    envTitle->setObjectName("dashboardCardTitle");
    auto* envHint = new QLabel("Host prerequisites and runtime readiness at a glance.", envGroup);
    envHint->setObjectName("dashboardCardHint");
    envHint->setWordWrap(true);
    envLayout->addWidget(envTitle, 0, 0, 1, 2);
    envLayout->addWidget(envHint, 1, 0, 1, 2);

    envLayout->addWidget(new QLabel("TShark", envGroup), 2, 0);
    envLayout->addWidget(new QLabel("Npcap", envGroup), 3, 0);

    m_tsharkStatusLabel = new QLabel("Unknown", envGroup);
    m_npcapStatusLabel = new QLabel("Unknown", envGroup);
    envLayout->addWidget(m_tsharkStatusLabel, 2, 1);
    envLayout->addWidget(m_npcapStatusLabel, 3, 1);

    auto* refreshEnvBtn = new QPushButton("Refresh Environment", envGroup);
    refreshEnvBtn->setFixedWidth(220);
    connect(refreshEnvBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onRefreshEnvironment);
    envLayout->addWidget(refreshEnvBtn, 4, 0, 1, 2);
    layout->addWidget(envGroup);

    auto* streamHealthGroup = new QFrame(contentWidget);
    streamHealthGroup->setObjectName("dashboardCard");
    auto* streamHealthLayout = new QVBoxLayout(streamHealthGroup);
    streamHealthLayout->setContentsMargins(16, 16, 16, 16);
    streamHealthLayout->setSpacing(12);
    auto* streamHealthTitle = new QLabel("Stream Health Summary", streamHealthGroup);
    streamHealthTitle->setObjectName("dashboardCardTitle");
    auto* streamHealthHint = new QLabel("Single authoritative summary with runtime, jitter, bitrate, and packet loss.", streamHealthGroup);
    streamHealthHint->setObjectName("dashboardCardHint");
    streamHealthHint->setWordWrap(true);

    auto* summaryGrid = new QGridLayout();
    summaryGrid->setContentsMargins(0, 2, 0, 0);
    summaryGrid->setHorizontalSpacing(12);
    summaryGrid->setVerticalSpacing(8);

    auto createSummaryRow = [streamHealthGroup](const QString& title) {
        auto* label = new QLabel(streamHealthGroup);
        label->setWordWrap(true);
        label->setTextFormat(Qt::RichText);
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        label->setStyleSheet("color:#0F172A;font-size:13px;line-height:1.5;");
        label->setText(QString("<span style=\"color:#64748B;font-weight:700;\">%1:</span> <span>--</span>").arg(title));
        return label;
    };

    m_probeSummaryRtspLabel = createSummaryRow("RTSP");
    m_probeSummaryRuntimeLabel = createSummaryRow("Runtime");
    m_probeSummaryTransportLabel = createSummaryRow("Transport");
    m_probeSummaryBufferLabel = createSummaryRow("Buffer");

    if (!m_probeInlineSummaryLabel) {
        m_probeInlineSummaryLabel = new QLabel(streamHealthGroup);
        m_probeInlineSummaryLabel->hide();
    }

    streamHealthLayout->addWidget(streamHealthTitle);
    streamHealthLayout->addWidget(streamHealthHint);
    summaryGrid->addWidget(m_probeSummaryRtspLabel, 0, 0);
    summaryGrid->addWidget(m_probeSummaryRuntimeLabel, 1, 0);
    summaryGrid->addWidget(m_probeSummaryTransportLabel, 2, 0);
    summaryGrid->addWidget(m_probeSummaryBufferLabel, 3, 0);
    streamHealthLayout->addLayout(summaryGrid);
    layout->addWidget(streamHealthGroup);

    auto* controlGroup = new QFrame(contentWidget);
    controlGroup->setObjectName("dashboardCard");
    auto* controlLayout = new QVBoxLayout(controlGroup);
    controlLayout->setContentsMargins(16, 16, 16, 16);
    controlLayout->setSpacing(12);
    auto* controlTitle = new QLabel("Engine Controls", controlGroup);
    controlTitle->setObjectName("dashboardCardTitle");
    auto* controlHint = new QLabel("Turn analysis surfaces on and off without changing the session pipeline.", controlGroup);
    controlHint->setObjectName("dashboardCardHint");
    controlHint->setWordWrap(true);
    controlLayout->addWidget(controlTitle);
    controlLayout->addWidget(controlHint);

    m_enableSignalingCheck = new QCheckBox("Show signaling records", controlGroup);
    m_enablePerformanceCheck = new QCheckBox("Show sequence diagram", controlGroup);
    m_enableExpertCheck = new QCheckBox("Show deep diagnosis", controlGroup);
    m_enableGopCheck = new QCheckBox("Show GOP analysis", controlGroup);
    m_enableDiagnosticTimelineCheck = new QCheckBox("Show Forensic Timeline", controlGroup);
    m_enableRtpInventoryCheck = new QCheckBox("Show RTP Inventory", controlGroup);
    m_enableQosCheck = new QCheckBox("Show QoS charts", controlGroup);
    m_enableSdpCheck = new QCheckBox("Show SDP translation", controlGroup);
    m_enableAudioCheck = new QCheckBox("Show audio analysis", controlGroup);
    m_enableAiCheck = new QCheckBox("Show AI analysis", controlGroup);
    m_hideKeepAliveCheck = new QCheckBox("Hide keep-alive packets", controlGroup);

    m_enableSignalingCheck->setChecked(false);
    m_enablePerformanceCheck->setChecked(false);
    m_enableExpertCheck->setChecked(false);
    m_enableGopCheck->setChecked(false);
    m_enableDiagnosticTimelineCheck->setChecked(false);
    m_enableRtpInventoryCheck->setChecked(false);
    m_enableQosCheck->setChecked(false);
    m_enableSdpCheck->setChecked(false);
    m_enableAudioCheck->setChecked(false);
    m_enableAiCheck->setChecked(false);
    m_hideKeepAliveCheck->setChecked(false);

    auto* optionsGrid = new QGridLayout();
    optionsGrid->setHorizontalSpacing(18);
    optionsGrid->setVerticalSpacing(8);
    optionsGrid->addWidget(m_enableSignalingCheck, 0, 0);
    optionsGrid->addWidget(m_enablePerformanceCheck, 0, 1);
    optionsGrid->addWidget(m_enableExpertCheck, 1, 0);
    optionsGrid->addWidget(m_enableGopCheck, 1, 1);
    optionsGrid->addWidget(m_enableDiagnosticTimelineCheck, 2, 0);
    optionsGrid->addWidget(m_enableRtpInventoryCheck, 2, 1);
    optionsGrid->addWidget(m_enableQosCheck, 3, 0);
    optionsGrid->addWidget(m_enableSdpCheck, 3, 1);
    optionsGrid->addWidget(m_enableAudioCheck, 4, 0);
    optionsGrid->addWidget(m_enableAiCheck, 4, 1);
    optionsGrid->addWidget(m_hideKeepAliveCheck, 5, 0);
    optionsGrid->setColumnStretch(0, 1);
    optionsGrid->setColumnStretch(1, 1);
    controlLayout->addLayout(optionsGrid);

    auto* presetRow = new QHBoxLayout();
    auto* fullModeBtn = new QPushButton("Enable Full Diagnostics", controlGroup);
    auto* liteModeBtn = new QPushButton("Disable Optional Views", controlGroup);
    fullModeBtn->setObjectName("aiPrimaryButton");
    fullModeBtn->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    liteModeBtn->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    presetRow->addWidget(fullModeBtn);
    presetRow->addWidget(liteModeBtn);
    presetRow->addStretch();
    controlLayout->addLayout(presetRow);
    layout->addWidget(controlGroup);

    connect(m_hideKeepAliveCheck, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_expertModel) {
            m_expertModel->setHideKeepAlive(checked);
        }
        if (m_packetManager) {
            m_packetManager->setHideKeepAlive(checked);
        }
        if (auto* seq = m_sequenceDiagramWidget
                ? qobject_cast<SequenceDiagramWidget*>(m_sequenceDiagramWidget)
                : nullptr) {
            seq->onHideKeepAliveToggled(checked);
        } else if (m_sequenceDiagramWidget) {
            if (auto* child = m_sequenceDiagramWidget->findChild<SequenceDiagramWidget*>()) {
                child->onHideKeepAliveToggled(checked);
            }
        }
    });

    connect(fullModeBtn, &QPushButton::clicked, this, [this]() {
        m_enableSignalingCheck->setChecked(true);
        m_enablePerformanceCheck->setChecked(true);
        m_enableExpertCheck->setChecked(true);
        m_enableGopCheck->setChecked(true);
        m_enableDiagnosticTimelineCheck->setChecked(true);
        m_enableRtpInventoryCheck->setChecked(true);
        m_enableQosCheck->setChecked(true);
        m_enableSdpCheck->setChecked(true);
        m_enableAudioCheck->setChecked(true);
        m_enableAiCheck->setChecked(true);
    });

    connect(liteModeBtn, &QPushButton::clicked, this, [this]() {
        m_enableSignalingCheck->setChecked(false);
        m_enablePerformanceCheck->setChecked(false);
        m_enableExpertCheck->setChecked(false);
        m_enableGopCheck->setChecked(false);
        m_enableDiagnosticTimelineCheck->setChecked(false);
        m_enableRtpInventoryCheck->setChecked(false);
        m_enableQosCheck->setChecked(false);
        m_enableSdpCheck->setChecked(false);
        m_enableAudioCheck->setChecked(false);
        m_enableAiCheck->setChecked(false);
    });

    auto onCheckToggled = [this](bool) {
        updateTabVisibility();
        if (m_tshark) {
            // Keep packet ingestion cadence independent from tab visibility.
            m_tshark->setBatchInterval(m_targetBatchInterval);
        }
    };
    connect(m_enableSignalingCheck, &QCheckBox::toggled, this, onCheckToggled);
    connect(m_enablePerformanceCheck, &QCheckBox::toggled, this, onCheckToggled);
    connect(m_enableExpertCheck, &QCheckBox::toggled, this, onCheckToggled);
    connect(m_enableGopCheck, &QCheckBox::toggled, this, onCheckToggled);
    connect(m_enableDiagnosticTimelineCheck, &QCheckBox::toggled, this, onCheckToggled);
    connect(m_enableRtpInventoryCheck, &QCheckBox::toggled, this, onCheckToggled);
    connect(m_enableQosCheck, &QCheckBox::toggled, this, onCheckToggled);
    connect(m_enableSdpCheck, &QCheckBox::toggled, this, onCheckToggled);
    connect(m_enableAudioCheck, &QCheckBox::toggled, this, onCheckToggled);
    connect(m_enableAiCheck, &QCheckBox::toggled, this, onCheckToggled);

    auto* probeGroup = new QFrame(contentWidget);
    probeGroup->setObjectName("dashboardCard");
    auto* probeLayout = new QVBoxLayout(probeGroup);
    probeLayout->setContentsMargins(16, 16, 16, 16);
    probeLayout->setSpacing(10);
    auto* probeTitle = new QLabel("Probe Linkage", probeGroup);
    probeTitle->setObjectName("dashboardCardTitle");
    auto* probeHint = new QLabel("Linkage state and runtime logs remain visually separate.", probeGroup);
    probeHint->setObjectName("dashboardCardHint");
    probeHint->setWordWrap(true);
    probeLayout->addWidget(probeTitle);
    probeLayout->addWidget(probeHint);

    auto* probeHeader = new QWidget(probeGroup);
    auto* probeHeaderLayout = new QHBoxLayout(probeHeader);
    probeHeaderLayout->setContentsMargins(0, 0, 0, 0);

    m_probeConnectionStatus = new QLabel("Probe: disconnected", probeHeader);

    m_probeLinkageToggle = new QPushButton("Enable Probe Linkage", probeHeader);
    m_probeLinkageToggle->setCheckable(true);
    m_probeLinkageToggle->setChecked(true);
    m_probeLinkageToggle->setFixedWidth(180);
    connect(m_probeLinkageToggle, &QPushButton::toggled, this, &RTSPAnalysisPage::onToggleProbeLinkage);

    probeHeaderLayout->addWidget(m_probeConnectionStatus);
    probeHeaderLayout->addSpacing(12);
    probeHeaderLayout->addWidget(m_probeLinkageToggle);
    probeLayout->addWidget(probeHeader);

    m_probeLogView = new QTextEdit(probeGroup);
    m_probeLogView->setReadOnly(true);
    m_probeLogView->setPlaceholderText("Frontend / probe interaction log");
    m_probeLogView->setObjectName("dashboardLog");

    m_backendLogView = new QTextEdit(probeGroup);
    m_backendLogView->setReadOnly(true);
    m_backendLogView->setPlaceholderText("Backend stdout / stderr");
    m_backendLogView->setObjectName("dashboardLog");

    m_logSplitter = new QSplitter(Qt::Horizontal, probeGroup);
    m_logSplitter->addWidget(m_probeLogView);
    m_logSplitter->addWidget(m_backendLogView);
    m_logSplitter->setStretchFactor(0, 1);
    m_logSplitter->setStretchFactor(1, 1);
    m_logSplitter->setMinimumHeight(220);

    auto* logToolbar = new QHBoxLayout();
    auto* logLabel = new QLabel("Runtime logs", probeGroup);
    logLabel->setObjectName("dashboardCardTitle");
    logToolbar->addWidget(logLabel);
    logToolbar->addStretch();

    auto* copyLogBtn = new QPushButton("Copy Logs", probeGroup);
    auto* clearLogBtn = new QPushButton("Clear Logs", probeGroup);
    connect(copyLogBtn, &QPushButton::clicked, this, [this]() {
        QString allLog = QStringLiteral("--- FRONTEND LOG ---\n%1\n\n--- BACKEND LOG ---\n%2")
            .arg(m_probeLogView ? m_probeLogView->toPlainText() : QString(),
                 m_backendLogView ? m_backendLogView->toPlainText() : QString());
        QGuiApplication::clipboard()->setText(allLog);
    });
    connect(clearLogBtn, &QPushButton::clicked, this, [this]() {
        if (m_probeLogView) {
            m_probeLogView->clear();
        }
        if (m_backendLogView) {
            m_backendLogView->clear();
        }
    });
    logToolbar->addWidget(copyLogBtn);
    logToolbar->addWidget(clearLogBtn);

    probeLayout->addLayout(logToolbar);
    probeLayout->addWidget(m_logSplitter, 1);
    layout->addWidget(probeGroup);

    scrollArea->setWidget(contentWidget);
    m_dashboardWidget = scrollArea;
}

} // namespace nccs
