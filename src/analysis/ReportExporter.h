#pragma once

#include <QString>
#include <QVector>
#include <QMap>
#include "analysis/RTSPDataModels.h"

namespace nccs {

// Export report to JSON and save to file. Returns true on success, false and sets outError on failure.
bool exportReportToJsonFile(const QString& filePath,
    const QString& targetUrl,
    const QVector<SignalingRecord>& signalingRecords,
    const SDPInfo& sdpInfo,
    const QVector<RTPStats>& qosSamples,
    const QVector<Anomaly>& anomalies,
    const ComplianceScore& complianceScore,
    const TransportHealthScore& transportScore,
    const QVector<NALUInfo>& naluRecords = {},
    const QMap<QString, double>& protocolDistribution = {},
    const CodecScore& codecScore = {},
    QString* outError = nullptr);

// Export report to Markdown and save to file. Allows appending shadow logs and anomaly snapshots.
bool exportReportToMarkdownFile(const QString& filePath,
    const QString& targetUrl,
    const QVector<SignalingRecord>& signalingRecords,
    const SDPInfo& sdpInfo,
    const QVector<RTPStats>& qosSamples,
    const QVector<Anomaly>& anomalies,
    const ComplianceScore& complianceScore,
    const TransportHealthScore& transportScore,
    const QVector<NALUInfo>& naluRecords = {},
    const QMap<QString, double>& protocolDistribution = {},
    const CodecScore& codecScore = {},
    const QVector<PacketSummary>& expertPackets = {},
    const QString& signalingShadowLog = QString(),
    const QVector<QString>& anomalySnapshots = QVector<QString>(),
    QString* outError = nullptr);

} // namespace nccs
