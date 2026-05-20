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
#include <QVBoxLayout>

#include "ui/qt/SequenceDiagramWidget.h"

namespace nccs {

void RTSPAnalysisPage::setupDashboardPage()
{
    auto* contentWidget = new QWidget(this);
    auto* layout = new QVBoxLayout(contentWidget);
    layout->setContentsMargins(20, 20, 20, 20);
    layout->setSpacing(20);

    auto* envGroup = new QGroupBox("Environment", contentWidget);
    auto* envLayout = new QGridLayout(envGroup);
    envLayout->setContentsMargins(15, 20, 15, 15);
    envLayout->setSpacing(12);

    envLayout->addWidget(new QLabel("TShark", envGroup), 0, 0);
    envLayout->addWidget(new QLabel("Npcap", envGroup), 1, 0);

    m_tsharkStatusLabel = new QLabel("Unknown", envGroup);
    m_npcapStatusLabel = new QLabel("Unknown", envGroup);
    envLayout->addWidget(m_tsharkStatusLabel, 0, 1);
    envLayout->addWidget(m_npcapStatusLabel, 1, 1);

    auto* refreshEnvBtn = new QPushButton("Refresh Environment", envGroup);
    refreshEnvBtn->setFixedWidth(220);
    connect(refreshEnvBtn, &QPushButton::clicked, this, &RTSPAnalysisPage::onRefreshEnvironment);
    envLayout->addWidget(refreshEnvBtn, 2, 0, 1, 2);
    layout->addWidget(envGroup);

    auto* controlGroup = new QGroupBox("Engine Controls", contentWidget);
    auto* controlLayout = new QVBoxLayout(controlGroup);
    controlLayout->setContentsMargins(15, 20, 15, 15);
    controlLayout->setSpacing(12);

    m_enableSignalingCheck = new QCheckBox("Show signaling records", controlGroup);
    m_enablePerformanceCheck = new QCheckBox("Show sequence diagram", controlGroup);
    m_enableExpertCheck = new QCheckBox("Show deep diagnosis", controlGroup);
    m_enableGopCheck = new QCheckBox("Show GOP analysis", controlGroup);
    m_enableDiagnosticTimelineCheck = new QCheckBox("Show Forensic Timeline", controlGroup);
    m_enableRtpInventoryCheck = new QCheckBox("Show RTP Inventory", controlGroup);
    m_enableQosCheck = new QCheckBox("Show QoS charts", controlGroup);
    m_enableSdpCheck = new QCheckBox("Show SDP translation", controlGroup);
    m_enableAiCheck = new QCheckBox("Show AI analysis", controlGroup);
    m_hideKeepAliveCheck = new QCheckBox("Hide keep-alive packets", controlGroup);

    m_enableSignalingCheck->setChecked(false);
    m_enablePerformanceCheck->setChecked(false);
    m_enableExpertCheck->setChecked(false);
    m_enableGopCheck->setChecked(false);
    m_enableDiagnosticTimelineCheck->setChecked(true);
    m_enableRtpInventoryCheck->setChecked(true);
    m_enableQosCheck->setChecked(false);
    m_enableSdpCheck->setChecked(false);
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
    optionsGrid->addWidget(m_enableAiCheck, 4, 0);
    optionsGrid->addWidget(m_hideKeepAliveCheck, 4, 1);
    optionsGrid->setColumnStretch(0, 1);
    optionsGrid->setColumnStretch(1, 1);
    controlLayout->addLayout(optionsGrid);

    auto* presetRow = new QHBoxLayout();
    auto* fullModeBtn = new QPushButton("Enable Full Diagnostics", controlGroup);
    auto* liteModeBtn = new QPushButton("Disable Optional Views", controlGroup);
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
    connect(m_enableAiCheck, &QCheckBox::toggled, this, onCheckToggled);

    auto* probeGroup = new QGroupBox("Probe Linkage", contentWidget);
    auto* probeLayout = new QVBoxLayout(probeGroup);
    probeLayout->setContentsMargins(15, 20, 15, 15);

    auto* probeHeader = new QWidget(probeGroup);
    auto* probeHeaderLayout = new QHBoxLayout(probeHeader);
    probeHeaderLayout->setContentsMargins(0, 0, 0, 0);

    m_probeConnectionStatus = new QLabel("Probe: disconnected", probeHeader);
    m_probeSummaryLabel = new QLabel("Backend summary: waiting for data", probeHeader);

    m_probeLinkageToggle = new QPushButton("Enable Probe Linkage", probeHeader);
    m_probeLinkageToggle->setCheckable(true);
    m_probeLinkageToggle->setChecked(true);
    m_probeLinkageToggle->setFixedWidth(180);
    connect(m_probeLinkageToggle, &QPushButton::toggled, this, &RTSPAnalysisPage::onToggleProbeLinkage);

    probeHeaderLayout->addWidget(m_probeConnectionStatus);
    probeHeaderLayout->addSpacing(12);
    probeHeaderLayout->addWidget(m_probeSummaryLabel, 1);
    probeHeaderLayout->addWidget(m_probeLinkageToggle);
    probeLayout->addWidget(probeHeader);

    m_probeLogView = new QTextEdit(probeGroup);
    m_probeLogView->setReadOnly(true);
    m_probeLogView->setPlaceholderText("Frontend / probe interaction log");
    m_probeLogView->setStyleSheet("background:#111;color:#8afc8a;font-family:Consolas,monospace;");

    m_backendLogView = new QTextEdit(probeGroup);
    m_backendLogView->setReadOnly(true);
    m_backendLogView->setPlaceholderText("Backend stdout / stderr");
    m_backendLogView->setStyleSheet("background:#111;color:#ffd27f;font-family:Consolas,monospace;");

    m_logSplitter = new QSplitter(Qt::Horizontal, probeGroup);
    m_logSplitter->addWidget(m_probeLogView);
    m_logSplitter->addWidget(m_backendLogView);
    m_logSplitter->setStretchFactor(0, 1);
    m_logSplitter->setStretchFactor(1, 1);
    m_logSplitter->setMinimumHeight(220);

    auto* logToolbar = new QHBoxLayout();
    logToolbar->addWidget(new QLabel("Runtime logs", probeGroup));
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

    auto* scrollArea = new QScrollArea(this);
    scrollArea->setWidgetResizable(true);
    scrollArea->setFrameShape(QFrame::NoFrame);
    scrollArea->setWidget(contentWidget);
    m_dashboardWidget = scrollArea;
}

} // namespace nccs
