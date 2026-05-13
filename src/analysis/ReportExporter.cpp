#include "ReportExporter.h"
#include "ReportExporterJson.h"
#include "ReportExporterMd.h"

namespace nccs {

bool exportReportToJsonFile(const QString& filePath,
    const QString& targetUrl,
    const QVector<SignalingRecord>& signalingRecords,
    const SDPInfo& sdpInfo,
    const QVector<RTPStats>& qosSamples,
    const QVector<Anomaly>& anomalies,
    const ComplianceScore& complianceScore,
    const TransportHealthScore& transportScore,
    const QVector<NALUInfo>& naluRecords,
    const QMap<QString, double>& protocolDistribution,
    const CodecScore& codecScore,
    QString* outError)
{
    ReportExporterJson exporter;
    QString jsonContent = exporter.exportReport(
        targetUrl,
        signalingRecords,
        sdpInfo,
        qosSamples,
        anomalies,
        complianceScore,
        transportScore,
        naluRecords,
        protocolDistribution,
        codecScore
    );

    if (jsonContent.isEmpty()) {
        if (outError) *outError = exporter.getLastError();
        return false;
    }

    if (!exporter.saveToFile(filePath, jsonContent)) {
        if (outError) *outError = exporter.getLastError();
        return false;
    }

    return true;
}

bool exportReportToMarkdownFile(const QString& filePath,
    const QString& targetUrl,
    const QVector<SignalingRecord>& signalingRecords,
    const SDPInfo& sdpInfo,
    const QVector<RTPStats>& qosSamples,
    const QVector<Anomaly>& anomalies,
    const ComplianceScore& complianceScore,
    const TransportHealthScore& transportScore,
    const QVector<NALUInfo>& naluRecords,
    const QMap<QString, double>& protocolDistribution,
    const CodecScore& codecScore,
    const QVector<PacketSummary>& expertPackets,
    const QString& signalingShadowLog,
    const QVector<QString>& anomalySnapshots,
    QString* outError)
{
    ReportExporterMd exporter;
    QString mdContent = exporter.exportReport(
        targetUrl,
        signalingRecords,
        sdpInfo,
        qosSamples,
        anomalies,
        complianceScore,
        transportScore,
        naluRecords,
        protocolDistribution,
        codecScore,
        expertPackets
    );

    if (mdContent.isEmpty()) {
        if (outError) *outError = exporter.getLastError();
        return false;
    }

    // Append shadow logs and anomaly snapshots if present
    if (!signalingShadowLog.isEmpty()) {
        mdContent += "\n\n## --- Shadow Diagnostic Evidence ---\n";
        mdContent += "```text\n" + signalingShadowLog + "```\n\n";
    }

    if (!anomalySnapshots.isEmpty()) {
        mdContent += "\n\n### Anomaly Snapshots\n";
        for (const QString& s : anomalySnapshots) mdContent += s + "\n";
    }

    // Save file
    if (!exporter.saveToFile(filePath, mdContent)) {
        if (outError) *outError = exporter.getLastError();
        return false;
    }

    return true;
}

} // namespace nccs
