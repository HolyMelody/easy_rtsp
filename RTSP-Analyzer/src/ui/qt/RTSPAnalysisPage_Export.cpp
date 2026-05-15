#include "RTSPAnalysisPage.h"

#include <QDateTime>
#include <QFileDialog>

#include "ModernMessageDialog.h"
#include "analysis/ReportExporter.h"
#include "analysis/ReportExporterMd.h"

namespace nccs {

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

} // namespace nccs
