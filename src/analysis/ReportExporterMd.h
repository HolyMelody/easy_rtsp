#pragma once

#include <QString>
#include <QVector>
#include <QFile>
#include <QTextStream>
#include "analysis/RTSPDataModels.h"
#include "analysis/NALUParser.h"

namespace nccs {

class ReportExporterMd
{
public:
    ReportExporterMd();
    ~ReportExporterMd() = default;

    // Export complete analysis report to Markdown
    QString exportReport(const QString& targetUrl,
                        const QVector<SignalingRecord>& signalingRecords,
                        const SDPInfo& sdpInfo,
                        const QVector<RTPStats>& qosSamples,
                        const QVector<Anomaly>& anomalies,
                        const ComplianceScore& complianceScore,
                        const TransportHealthScore& transportScore,
                        const QVector<NALUInfo>& naluRecords = {},
                        const QMap<QString, double>& protocolDistribution = {},
                        const CodecScore& codecScore = {},
                        const QVector<PacketSummary>& expertPackets = {});

    // Save to file
    bool saveToFile(const QString& filePath, const QString& mdContent);

    // Get last error
    QString getLastError() const;

private:
    // Section generators
    QString generateHeader(const QString& targetUrl);
    QString generateComplianceSection(const ComplianceScore& compliance, const TransportHealthScore& transport);
    QString generateCodecSection(const CodecScore& codec);
    QString generateSignalingSequence(const QVector<SignalingRecord>& records);
    QString generateNaluTimeline(const QVector<NALUInfo>& naluRecords);
    QString generateKeyframePayloads(const QVector<NALUInfo>& naluRecords);
    QString generateSDPSection(const SDPInfo& sdpInfo);
    QString generateAnomalySection(const QVector<Anomaly>& anomalies);
    QString generateQoSSection(const QVector<RTPStats>& samples);
    QString generateProtocolDistributionSection(const QMap<QString, double>& protocolDistribution);
    QString generateExpertPacketsSection(const QVector<PacketSummary>& packets);
    QString generateFooter();

    // Helpers
    QString escapeMd(const QString& text);
    QString timestampToString(qint64 timestampMs);
    QString confidenceToString(ConfidenceLevel level);

private:
    QString m_lastError;
};

} // namespace nccs
