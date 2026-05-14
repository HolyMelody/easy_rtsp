#include "RTSPAnalysisPage.h"

#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QMenu>
#include <QUrl>

#include "ModernMessageDialog.h"
#include "analysis/ReportExporter.h"
#include "analysis/ReportExporterMd.h"
#include "infrastructure/EnvironmentChecker.h"
#include "ui/qt/PacketDetailPresenter.h"

namespace nccs {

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

void RTSPAnalysisPage::generateDemoData()
{
}

} // namespace nccs
