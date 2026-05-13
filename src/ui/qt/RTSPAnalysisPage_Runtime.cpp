#include "RTSPAnalysisPage.h"

#include <QDateTime>
#include <QClipboard>
#include <QFile>
#include <QFileDialog>
#include <QGuiApplication>
#include <QListWidgetItem>
#include <QMenu>
#include <QTextStream>
#include <QUrl>

#include "ModernMessageDialog.h"
#include "analysis/AssessmentReportBuilder.h"
#include "analysis/ReportExporter.h"
#include "analysis/ReportExporterMd.h"
#include "analysis/ScoresUpdater.h"
#include "infrastructure/EnvironmentChecker.h"
#include "ui/qt/PacketDetailPresenter.h"
#include "ui/qt/UiTheme.h"

namespace nccs {

namespace {

QMap<QString, QString> collectDeductions(const QSet<QString>& keys, const QMap<QString, QString>& details)
{
    QMap<QString, QString> result;
    for (const auto& key : keys) {
        const QString detail = details.value(key);
        if (!detail.isEmpty()) {
            result.insert(key, detail);
        }
    }
    return result;
}

} // namespace

void RTSPAnalysisPage::onPlayClicked()
{
    if (!m_urlInput || !m_analyzer || !m_videoWidget) {
        ModernMessageDialog::showError(this, "Initialization Error", "The analysis page is not fully initialized.");
        return;
    }

    const QString url = m_urlInput->text().trimmed();
    if (url.isEmpty()) {
        ModernMessageDialog::showWarning(this, "Invalid URL", "Please enter a valid RTSP URL.");
        return;
    }

    if (m_probeLinkageToggle && !m_probeLinkageToggle->isChecked()) {
        m_probeLinkageToggle->setChecked(true);
    }
    m_shouldBeConnected = !m_probeLinkageToggle || m_probeLinkageToggle->isChecked();

    const QString iface = m_interfaceCombo ? m_interfaceCombo->currentData().toString() : QString("AUTO");
    proceedWithPlay(url, iface);
}

void RTSPAnalysisPage::proceedWithPlay(const QString& url, const QString& selectedIface)
{
    if (!m_analyzer || !m_videoWidget) {
        return;
    }

    if (m_signalingTable) {
        m_signalingTable->setRowCount(0);
    }
    if (m_sdpTranslationText) {
        m_sdpTranslationText->clear();
    }
    if (m_protocolTree) {
        m_protocolTree->clear();
    }
    if (m_hexView) {
        m_hexView->clear();
    }
    if (m_protocolPieWidget) {
        m_protocolPieWidget->clear();
    }

    m_signalingShadowLog.clear();
    m_anomalySnapshots.clear();
    m_uiFrameToBackendFrame.clear();
    m_useBackendTruth = false;
    m_lastBackendDataTime = 0;
    m_lastRealPacketTimestamp = 0.0;
    if (m_packetDetailPresenter) {
        m_packetDetailPresenter->clear();
    }
    m_lastSdpInfo = SDPInfo();
    m_qosSamples.clear();
    m_gopHistory.clear();
    m_naluPendingQueue.clear();
    m_historicalDeductionKeys.clear();
    m_historicalDeductionDetails.clear();

    if (m_packetManager) {
        m_packetManager->clear();
        m_packetManager->resetSequence(0);
        m_packetManager->setForceOverwriteSequence(false);
    }
    if (m_expertModel) {
        m_expertModel->setFilter(QString(), QString(), QString());
        m_expertModel->forceRefresh();
    }

    if (m_statusLabel) {
        m_statusLabel->setText("Connecting...");
        m_statusLabel->setToolTip(url);
    }

    reconnectProbeSignals();
    m_analyzer->startAnalysis(url);
    m_videoWidget->play(url);
    m_isAnalyzing = true;

    if (m_playButton) {
        m_playButton->setEnabled(true);
    }

    const auto envStatus = EnvironmentChecker::checkAll();
    const bool canUseLocalCapture = envStatus.isAdmin && envStatus.tsharkAvailable && envStatus.npcapAvailable;
    if (canUseLocalCapture && m_probeLogView) {
        m_probeLogView->append("[INFO] Local capture prerequisites are ready.");
    }

    connect(m_analyzer, &RTSPAnalyzerThread::rtpPortDiscovered, this, [this, url](int port) {
        if (port <= 0 || !m_tshark || m_tshark->isRunning()) {
            return;
        }
        const QString host = QUrl(url).host();
        const QString iface = m_tshark->detectInterfaceForHost(host);
        if (!iface.isEmpty()) {
            m_tshark->startLiveCapture(iface, QString(), QString(), port);
        }
    }, Qt::SingleShotConnection);

    if (m_probeClient && m_probeClient->isConnected() && m_probeLinkageToggle && m_probeLinkageToggle->isChecked()) {
        QString iface = selectedIface;
        if (iface == "AUTO") {
            iface.clear();
        }
        if (iface.isEmpty() && m_tshark) {
            const QString host = QUrl(url).host();
            m_tshark->cacheInterfaceList();
            iface = m_tshark->detectInterfaceForHost(host);
        }
        m_probeClient->sendSubscribeDiagnosis();
        m_probeClient->sendStartCapture(url, iface);
    }
}

void RTSPAnalysisPage::onPauseClicked()
{
    if (!m_isAnalyzing) {
        return;
    }

    if (m_analyzer) {
        m_analyzer->stopAnalysis();
    }
    if (m_videoWidget) {
        m_videoWidget->stop();
    }
    if (m_tshark && m_tshark->isRunning()) {
        m_tshark->stopCapture();
    }
    if (m_probeClient && m_probeClient->isConnected()) {
        m_probeClient->sendStopCapture();
    }
    if (m_statusLabel) {
        m_statusLabel->setText("Stopped");
    }
    m_isAnalyzing = false;
}

void RTSPAnalysisPage::onExportJson()
{
    if (!m_analyzer || !m_urlInput) {
        return;
    }

    const QString filePath = QFileDialog::getSaveFileName(
        this,
        "Export JSON Report",
        QString("rtsp_analysis_%1.json").arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")),
        "JSON Files (*.json)");

    if (filePath.isEmpty()) {
        return;
    }

    QMap<QString, double> protocolDistribution;
    if (m_packetManager) {
        const int total = static_cast<int>(m_packetManager->count());
        const int startIndex = qMax(0, total - 1000);
        for (int i = startIndex; i < total; ++i) {
            const auto packet = m_packetManager->getAt(i);
            protocolDistribution[packet.protocol] = protocolDistribution.value(packet.protocol, 0.0) + 1.0;
        }
    }

    const QVector<SignalingRecord> signalingRecords = m_analyzer->getSignalingRecords();
    const QVector<Anomaly> anomalies = m_analyzer->getAnomalies();
    const SDPInfo sdpInfo = m_lastSdpInfo.mediaStreams.isEmpty() ? m_analyzer->getSDPInfo() : m_lastSdpInfo;
    const ComplianceScore compliance = m_complianceScorer
        ? m_complianceScorer->calculateScore(signalingRecords, sdpInfo, anomalies)
        : ComplianceScore();
    const TransportHealthScore transport = m_transportScorer
        ? m_transportScorer->calculateScore(m_qosSamples)
        : TransportHealthScore();
    const CodecScore codec = m_codecScorer
        ? m_codecScorer->calculateScore(m_gopHistory, m_analyzer->getGopMetrics(), sdpInfo)
        : CodecScore();

    QString error;
    if (exportReportToJsonFile(filePath,
                               m_urlInput->text().trimmed(),
                               signalingRecords,
                               sdpInfo,
                               m_qosSamples,
                               anomalies,
                               compliance,
                               transport,
                               m_analyzer->getNaluRecords(),
                               protocolDistribution,
                               codec,
                               &error)) {
        ModernMessageDialog::showInfo(this, "Export Complete", QString("JSON report saved to:\n%1").arg(filePath));
    } else {
        ModernMessageDialog::showError(this, "Export Failed", error);
    }
}

void RTSPAnalysisPage::onExportMarkdown()
{
    if (m_analysisTabs && m_analysisTabs->currentWidget() == m_scoreDashboardWidget) {
        exportDashboardMarkdown();
        return;
    }

    if (!m_analyzer || !m_urlInput) {
        return;
    }

    const QString filePath = QFileDialog::getSaveFileName(
        this,
        "Export Markdown Report",
        QString("rtsp_analysis_%1.md").arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")),
        "Markdown Files (*.md)");

    if (filePath.isEmpty()) {
        return;
    }

    QVector<PacketSummary> expertPackets;
    if (m_packetManager) {
        const size_t count = m_packetManager->count();
        expertPackets.reserve(static_cast<int>(count));
        for (size_t i = 0; i < count; ++i) {
            expertPackets.append(m_packetManager->getAt(i));
        }
    }

    QMap<QString, double> protocolDistribution;
    for (const auto& packet : expertPackets) {
        protocolDistribution[packet.protocol] = protocolDistribution.value(packet.protocol, 0.0) + 1.0;
    }

    const QVector<SignalingRecord> signalingRecords = m_analyzer->getSignalingRecords();
    const QVector<Anomaly> anomalies = m_analyzer->getAnomalies();
    const SDPInfo sdpInfo = m_lastSdpInfo.mediaStreams.isEmpty() ? m_analyzer->getSDPInfo() : m_lastSdpInfo;
    const ComplianceScore compliance = m_complianceScorer
        ? m_complianceScorer->calculateScore(signalingRecords, sdpInfo, anomalies)
        : ComplianceScore();
    const TransportHealthScore transport = m_transportScorer
        ? m_transportScorer->calculateScore(m_qosSamples)
        : TransportHealthScore();
    const CodecScore codec = m_codecScorer
        ? m_codecScorer->calculateScore(m_gopHistory, m_analyzer->getGopMetrics(), sdpInfo)
        : CodecScore();

    QString error;
    if (exportReportToMarkdownFile(filePath,
                                   m_urlInput->text().trimmed(),
                                   signalingRecords,
                                   sdpInfo,
                                   m_qosSamples,
                                   anomalies,
                                   compliance,
                                   transport,
                                   m_analyzer->getNaluRecords(),
                                   protocolDistribution,
                                   codec,
                                   expertPackets,
                                   m_signalingShadowLog,
                                   m_anomalySnapshots,
                                   &error)) {
        ModernMessageDialog::showInfo(this, "Export Complete", QString("Markdown report saved to:\n%1").arg(filePath));
    } else {
        ModernMessageDialog::showError(this, "Export Failed", error);
    }
}

void RTSPAnalysisPage::updateEnvironmentStatus()
{
    const auto status = EnvironmentChecker::checkAll();
    const auto setLabel = [](QLabel* label, bool ok, const QString& okText, const QString& badText) {
        if (!label) {
            return;
        }
        label->setText(ok ? okText : badText);
        label->setStyleSheet(ok ? theme::environmentOkStyle() : theme::environmentBadStyle());
    };

    setLabel(m_tsharkStatusLabel, status.tsharkAvailable, "Available", "Missing");
    setLabel(m_npcapStatusLabel, status.npcapAvailable, "Available", "Missing");

    if (m_probeSummaryLabel) {
        m_probeSummaryLabel->setText(status.isAdmin
            ? "Admin privileges detected"
            : "Admin privileges are required for local capture");
    }
}

void RTSPAnalysisPage::reconnectProbeSignals()
{
    if (!m_probeClient) {
        return;
    }

    disconnect(m_probeClient, &ProbeClient::packetSummaryReceived, this, nullptr);
    connect(m_probeClient, &ProbeClient::packetSummaryReceived, this, [this](PacketSummary packet) {
        m_lastBackendDataTime = QDateTime::currentMSecsSinceEpoch();
        m_useBackendTruth = true;
        const uint64_t backendFrameId = packet.frameNumber;
        if (m_packetManager) {
            const uint64_t uiFrameId = m_packetManager->getNextSequence();
            packet.frameNumber = uiFrameId;
            m_packetManager->addPacket(packet);
            const uint64_t mappedBackendId = backendFrameId > 0 ? backendFrameId : uiFrameId;
            m_uiFrameToBackendFrame[uiFrameId] = mappedBackendId;
        }
    });

    disconnect(m_probeClient, &ProbeClient::packetDetailReceived, this, nullptr);
    connect(m_probeClient, &ProbeClient::packetDetailReceived, this, [this](uint64_t frameNumber, const QString& json) {
        if (m_packetDetailPresenter) {
            m_packetDetailPresenter->handleProbePacketDetail(frameNumber, json);
        }
    });
}

void RTSPAnalysisPage::onProbeSummaryReceived(const ProbeSummary& summary)
{
    m_lastBackendDataTime = QDateTime::currentMSecsSinceEpoch();
    m_useBackendTruth = true;

    if (m_ppsValLabel) {
        m_ppsValLabel->setText(QString::number(summary.pps, 'f', 1));
    }
    if (m_bitrateValLabel) {
        m_bitrateValLabel->setText(QString::number(summary.bitrateKbps, 'f', 1));
    }
    if (m_lossValLabel) {
        m_lossValLabel->setText(QString::number(summary.packetLossRate, 'f', 2));
    }
    if (m_jitterValLabel) {
        m_jitterValLabel->setText(QString::number(summary.jitterMs, 'f', 1));
    }
    if (m_probeSummaryLabel) {
        m_probeSummaryLabel->setText(QString("PPS %1 | Bitrate %2 kbps | Loss %3% | Jitter %4 ms")
            .arg(QString::number(summary.pps, 'f', 1))
            .arg(QString::number(summary.bitrateKbps, 'f', 1))
            .arg(QString::number(summary.packetLossRate, 'f', 2))
            .arg(QString::number(summary.jitterMs, 'f', 1)));
    }
}

void RTSPAnalysisPage::onAutoReconnectTick()
{
    if (m_probeClient && !m_probeClient->isConnected()) {
        m_probeClient->connectToProbe("127.0.0.1", 9999);
    }
}

void RTSPAnalysisPage::setDeductions(const QMap<QString, QString>& activeDeductions)
{
    if (!m_deductionList) {
        return;
    }

    for (auto it = activeDeductions.begin(); it != activeDeductions.end(); ++it) {
        m_historicalDeductionKeys.insert(it.key());
        m_historicalDeductionDetails[it.key()] = it.value();
    }

    m_deductionList->clear();
    if (m_historicalDeductionKeys.isEmpty()) {
        m_deductionList->addItem("No active deductions.");
        return;
    }

    QStringList allKeys = m_historicalDeductionKeys.values();
    allKeys.sort();
    for (const QString& key : allKeys) {
        const bool active = activeDeductions.contains(key);
        QString text = QString("%1: %2").arg(key, m_historicalDeductionDetails.value(key));
        if (!active) {
            text += " (history)";
        }
        auto* item = new QListWidgetItem(text, m_deductionList);
        item->setForeground(active ? QColor("#D13438") : QColor("#8E8E93"));
        if (active) {
            QFont font = item->font();
            font.setBold(true);
            item->setFont(font);
        }
    }
}

void RTSPAnalysisPage::setupDeductionContextMenu()
{
    if (!m_deductionList) {
        return;
    }
    QMenu menu(this);
    QAction* copyAllAction = menu.addAction("Copy All Recommendations");
    QAction* exportAction = menu.addAction("Export Assessment Report");
    connect(copyAllAction, &QAction::triggered, this, &RTSPAnalysisPage::copyDeductionsToClipboard);
    connect(exportAction, &QAction::triggered, this, &RTSPAnalysisPage::exportDashboardMarkdown);
    menu.exec(QCursor::pos());
}

void RTSPAnalysisPage::copyDeductionsToClipboard()
{
    QMap<QString, QString> deductions = collectDeductions(m_historicalDeductionKeys, m_historicalDeductionDetails);
    if (deductions.isEmpty()) {
        ScoresContext ctx;
        ctx.analyzer = m_analyzer;
        ctx.complianceScorer = m_complianceScorer;
        ctx.transportScorer = m_transportScorer;
        ctx.codecScorer = m_codecScorer;
        ctx.complianceTable = m_complianceTable;
        ctx.overallScoreLabel = m_overallScoreLabel;
        ctx.scoreCategoryLabel = m_scoreCategoryLabel;
        ctx.transportScoreLabel = m_transportScoreLabel;
        ctx.codecScoreLabel = m_codecScoreLabel;
        ctx.complianceScoreLabel = m_complianceScoreLabel;
        ctx.qosSamples = &m_qosSamples;
        ctx.gopHistory = &m_gopHistory;
        ctx.lastSdpInfo = &m_lastSdpInfo;
        const AssessmentSnapshot snapshot = buildAssessmentSnapshot(ctx);
        deductions = snapshot.compliance.deductionDetails;
    }

    QGuiApplication::clipboard()->setText(buildAssessmentRecommendationText(deductions));
    ModernMessageDialog::showInfo(this, "Copied", "Recommendations copied to the clipboard.");
}

void RTSPAnalysisPage::exportDashboardMarkdown()
{
    const QString filePath = QFileDialog::getSaveFileName(
        this,
        "Export Assessment Report",
        QString("rtsp_assessment_%1.md").arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss")),
        "Markdown Files (*.md)");

    if (filePath.isEmpty()) {
        return;
    }

    ScoresContext ctx;
    ctx.analyzer = m_analyzer;
    ctx.complianceScorer = m_complianceScorer;
    ctx.transportScorer = m_transportScorer;
    ctx.codecScorer = m_codecScorer;
    ctx.complianceTable = m_complianceTable;
    ctx.overallScoreLabel = m_overallScoreLabel;
    ctx.scoreCategoryLabel = m_scoreCategoryLabel;
    ctx.transportScoreLabel = m_transportScoreLabel;
    ctx.codecScoreLabel = m_codecScoreLabel;
    ctx.complianceScoreLabel = m_complianceScoreLabel;
    ctx.qosSamples = &m_qosSamples;
    ctx.gopHistory = &m_gopHistory;
    ctx.lastSdpInfo = &m_lastSdpInfo;
    const AssessmentSnapshot snapshot = buildAssessmentSnapshot(ctx);
    QMap<QString, QString> deductions = collectDeductions(m_historicalDeductionKeys, m_historicalDeductionDetails);
    for (auto it = snapshot.compliance.deductionDetails.begin(); it != snapshot.compliance.deductionDetails.end(); ++it) {
        deductions[it.key()] = it.value();
    }

    AssessmentReportInput reportInput;
    reportInput.targetUrl = m_urlInput ? m_urlInput->text() : QString("unknown");
    reportInput.snapshot = snapshot;
    reportInput.deductions = deductions;
    reportInput.generatedAt = QDateTime::currentDateTime();
    const QString markdown = buildAssessmentReportMarkdown(reportInput);

    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        ModernMessageDialog::showError(this, "Export Failed", file.errorString());
        return;
    }
    QTextStream out(&file);
    out << markdown;
    file.close();
    ModernMessageDialog::showInfo(this, "Export Complete", QString("Assessment report saved to:\n%1").arg(filePath));
}

void RTSPAnalysisPage::generateDemoData()
{
}

} // namespace nccs
