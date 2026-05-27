#pragma once

#include <QString>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include "analysis/RTSPDataModels.h"
#include "analysis/NALUParser.h"

namespace nccs {

class ReportExporterJson
{
public:
    ReportExporterJson();
    ~ReportExporterJson() = default;
    
    // Export complete analysis report to JSON
    QString exportReport(const QString& targetUrl,
                        const QVector<SignalingRecord>& signalingRecords,
                        const SDPInfo& sdpInfo,
                        const QVector<RTPStats>& qosSamples,
                        const QVector<Anomaly>& anomalies,
                        const ComplianceScore& complianceScore,
                        const TransportHealthScore& transportScore,
                        const QVector<NALUInfo>& naluRecords = {},
                        const QMap<QString, double>& protocolDistribution = {},
                        const CodecScore& codecScore = {});
    
    // Export individual components
    QJsonObject exportMetadata(const QString& targetUrl);
    QJsonArray exportSignalingRecords(const QVector<SignalingRecord>& records);
    QJsonObject exportSDPInfo(const SDPInfo& sdpInfo);
    QJsonArray exportQoSSamples(const QVector<RTPStats>& samples);
    QJsonArray exportAnomalies(const QVector<Anomaly>& anomalies);
    QJsonObject exportScores(const ComplianceScore& compliance, const TransportHealthScore& transport, const CodecScore& codec, const AudioScore& audio = {});
    QJsonArray exportNaluRecords(const QVector<NALUInfo>& naluRecords);
    QJsonObject exportProtocolDistribution(const QMap<QString, double>& protocolDistribution);
    
    // Save to file
    bool saveToFile(const QString& filePath, const QString& jsonContent);
    
    // Get last error
    QString getLastError() const;

private:
    // Helper methods
    QJsonObject signaliingRecordToJson(const SignalingRecord& record);
    QJsonObject sdpMediaDescToJson(const SDPMediaDesc& media);
    QJsonObject rtpStatsToJson(const RTPStats& stats);
    QJsonObject anomalyToJson(const Anomaly& anomaly);
    QJsonObject complianceScoreToJson(const ComplianceScore& score);
    QJsonObject transportScoreToJson(const TransportHealthScore& score);
    
    QString confidenceLevelToString(ConfidenceLevel level);
    QString timestampToString(qint64 timestampMs);

private:
    QString m_lastError;
};

} // namespace nccs
