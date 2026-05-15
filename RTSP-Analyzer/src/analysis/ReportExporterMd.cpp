#include "ReportExporterMd.h"
#include <QDateTime>
#include <QDebug>
#include <QFile>
#include <QTextStream>

namespace nccs {

ReportExporterMd::ReportExporterMd() {}

QString ReportExporterMd::exportReport(const QString& targetUrl,
                                      const QVector<SignalingRecord>& signalingRecords,
                                      const SDPInfo& sdpInfo,
                                      const QVector<RTPStats>& qosSamples,
                                      const QVector<Anomaly>& anomalies,
                                      const ComplianceScore& complianceScore,
                                      const TransportHealthScore& transportScore,
                                      const QVector<NALUInfo>& naluRecords,
                                      const QMap<QString, double>& protocolDistribution,
                                      const CodecScore& codecScore,
                                      const QVector<PacketSummary>& expertPackets)
{
    QString report;
    report += generateHeader(targetUrl);
    report += generateComplianceSection(complianceScore, transportScore);
    report += generateCodecSection(codecScore);
    report += generateSignalingSequence(signalingRecords);
    report += generateExpertPacketsSection(expertPackets); // 鎻掑叆涓撳鎶ユ枃蹇収
    report += generateNaluTimeline(naluRecords);
    report += generateKeyframePayloads(naluRecords);
    report += generateSDPSection(sdpInfo);
    report += generateAnomalySection(anomalies);
    report += generateQoSSection(qosSamples);
    report += generateProtocolDistributionSection(protocolDistribution);
    report += generateFooter();
    return report;
}

bool ReportExporterMd::saveToFile(const QString& filePath, const QString& mdContent)
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        m_lastError = "Failed to open file for writing: " + file.errorString();
        return false;
    }
    QTextStream out(&file);
    out << mdContent;
    file.close();
    return true;
}

QString ReportExporterMd::getLastError() const
{
    return m_lastError;
}

QString ReportExporterMd::generateHeader(const QString& targetUrl)
{
    QString header = "# RTSP Analysis Report\n\n";
    header += QString("**Target URL:** `%1`  \n").arg(targetUrl);
    header += QString("**Export Time:** `%1`  \n\n").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss"));
    header += "**Field Units:** time is milliseconds unless marked seconds; loss rates are percent; bitrate is Kbps; sizes are bytes.  \n\n";
    header += "---\n\n";
    return header;
}

QString ReportExporterMd::generateComplianceSection(const ComplianceScore& compliance, const TransportHealthScore& transport)
{
    QString section = "## 1. Compliance & Health Summary\n\n";

    section += "### 1.1 Protocol Compliance\n";
    section += QString("| Metric | Score | Confidence |\n");
    section += QString("| :--- | :--- | :--- |\n");
    section += QString("| Overall Score | **%1** | - |\n").arg(compliance.overallScore, 0, 'f', 1);
    section += QString("| RFC 2326 Compliance | %1 | %2 |\n").arg(compliance.rfcCompliance, 0, 'f', 1).arg(confidenceToString(compliance.confidenceLevels.value("rfc")));
    section += QString("| SDP Standard | %1 | %2 |\n").arg(compliance.sdpStandard, 0, 'f', 1).arg(confidenceToString(compliance.confidenceLevels.value("sdp")));
    section += "\n";

    section += "### 1.2 Transport Health\n";
    section += QString("- **Smoothness Index:** %1/100\n").arg(transport.overallScore, 0, 'f', 1);
    section += QString("- **Packet Loss Rate:** %1%\n").arg(transport.packetLossRate, 0, 'f', 2);
    section += QString("- **Average Jitter:** %1 ms\n").arg(transport.jitterMs, 0, 'f', 2);
    section += QString("- **Average RTT:** %1 ms\n\n").arg(transport.rttMs, 0, 'f', 1);

    return section;
}

QString ReportExporterMd::generateCodecSection(const CodecScore& codec)
{
    QString section = "### 1.3 Codec Health (Video Content)\n";
    section += QString("| Metric | Score | Detail |\n");
    section += QString("| :--- | :--- | :--- |\n");
    section += QString("| **Codec Overall Score** | **%1** | - |\n").arg(codec.overallScore, 0, 'f', 1);
    section += QString("| GOP Stability | %1 | Avg Length: %2 ms |\n").arg(codec.gopStability, 0, 'f', 1).arg(codec.avgGopSize, 0, 'f', 0);
    section += QString("| I/P Size Ratio | %1 | Ratio: %2x |\n").arg(codec.iFrameRatioScore, 0, 'f', 1).arg(codec.iToPRatio, 0, 'f', 1);
    section += QString("| NALU Compliance | %1 | Missing SPS/PPS: %2 |\n").arg(codec.naluCompliance, 0, 'f', 1).arg(codec.missingSpsPpsCount);
    section += "\n";

    if (codec.overallScore < 70) {
        section += "> **[Expert Insight]** Low codec score detected. This usually indicates encoder instability or scene change detection being too aggressive, causing bursty bitrates.\n\n";
    }
    return section;
}

QString ReportExporterMd::generateSignalingSequence(const QVector<SignalingRecord>& records)
{
    QString section = "## 2. Signaling Sequence\n\n";
    section += "```mermaid\nsequenceDiagram\n    participant Client\n    participant Server\n";

    for (int i = 0; i < records.size(); ++i) {
        const SignalingRecord& record = records[i];
        QString arrow = (record.direction == "C->S") ? "->>" : "-->>";
        QString from = (record.direction == "C->S") ? "Client" : "Server";
        QString to = (record.direction == "C->S") ? "Server" : "Client";

        QString label;
        if (record.statusCode == 0) {
            label = record.method;
        } else {
            label = QString("%1 %2").arg(record.statusCode).arg(record.statusText);
        }

        section += QString("    %1%2%3: %4\n").arg(from).arg(arrow).arg(to).arg(label);

        if (record.latencyMs > 0 && record.direction == "S->C") {
            section += QString("    Note over Client,Server: RTT: %1ms\n").arg(record.latencyMs);
        }
    }

    section += "```\n\n";
    return section;
}

QString ReportExporterMd::generateNaluTimeline(const QVector<NALUInfo>& naluRecords)
{
    if (naluRecords.isEmpty()) return "";

    QString section = "## 2.5 NALU Timeline (Swimlane)\n\n";
    section += "```mermaid\ngantt\n    title Video Frame Sequence (NALU Types)\n    dateFormat  X\n    axisFormat %s\n    section Video Stream\n";

    int start = qMax(0, naluRecords.size() - 20);
    for (int i = start; i < naluRecords.size(); ++i) {
        const NALUInfo& nalu = naluRecords[i];
        QString colorClass = "other";
        if (nalu.type == NALUType::IDR) colorClass = "crit";
        else if (nalu.type == NALUType::SPS || nalu.type == NALUType::PPS || nalu.type == NALUType::VPS) colorClass = "done";
        else if (nalu.type == NALUType::Slice) colorClass = "active";

        section += QString("    %1 (size:%2) :%3, %4, 1ms\n")
            .arg(nalu.typeName)
            .arg(nalu.size)
            .arg(colorClass)
            .arg(nalu.timestampMs / 1000.0, 0, 'f', 3);
    }

    section += "```\n\n";
    return section;
}

QString ReportExporterMd::generateKeyframePayloads(const QVector<NALUInfo>& naluRecords)
{
    QString section = "## 2.6 Keyframe & Metadata Payloads (Hex Dump)\n\n";
    bool found = false;

    for (const auto& nalu : naluRecords) {
        if (!nalu.payload.isEmpty()) {
            found = true;
    section += QString("### %1 (at %2 ms, %3 bytes)\n")
                .arg(nalu.typeName)
                .arg(nalu.timestampMs)
                .arg(nalu.size);
            section += "```\n";
            section += QString(nalu.payload.toHex(' ')).toUpper();
            section += "\n```\n\n";
        }
    }

    if (!found) return "";
    return section;
}

QString ReportExporterMd::generateSDPSection(const SDPInfo& sdpInfo)
{
    QString section = "## 3. SDP Analysis\n\n";

    if (sdpInfo.rawLines.isEmpty()) {
        section += "*No SDP data captured.*\n\n";
        return section;
    }

    section += "### 3.1 Translated Description\n";
    QString translated = sdpInfo.translatedDescription;
    section += "> " + translated.replace("\n", "\n> ") + "\n\n";

    section += "### 3.2 Media Streams\n";
    section += "| Type | Codec | Port | Transport | Payload |\n";
    section += "| :--- | :--- | :--- | :--- | :--- |\n";
    for (int i = 0; i < sdpInfo.mediaStreams.size(); ++i) {
        const SDPMediaDesc& media = sdpInfo.mediaStreams[i];
        section += QString("| %1 | %2 | %3 | %4 | %5 |\n")
            .arg(media.mediaType).arg(media.codec).arg(QString::number(media.port))
            .arg(media.transport).arg(QString::number(media.payloadType));
    }
    section += "\n";

    if (!sdpInfo.warnings.isEmpty()) {
        section += "### 3.3 SDP Warnings\n";
        for (int i = 0; i < sdpInfo.warnings.size(); ++i) {
            section += QString("- %1\n").arg(sdpInfo.warnings[i]);
        }
        section += "\n";
    }

    return section;
}

QString ReportExporterMd::generateAnomalySection(const QVector<Anomaly>& anomalies)
{
    QString section = "## 4. Detected Anomalies\n\n";

    if (anomalies.isEmpty()) {
        section += "*No critical anomalies detected.*\n\n";
        return section;
    }

    section += "| Time | Severity | Category | Description | Suggestion |\n";
    section += "| :--- | :--- | :--- | :--- | :--- |\n";
    for (int i = 0; i < anomalies.size(); ++i) {
        const Anomaly& anomaly = anomalies[i];
        section += QString("| %1 | %2 | %3 | %4 | %5 |\n")
            .arg(timestampToString(anomaly.timestampMs))
            .arg(anomaly.severity)
            .arg(anomaly.category)
            .arg(anomaly.description)
            .arg(anomaly.suggestion);
    }
    section += "\n";
    return section;
}

QString ReportExporterMd::generateQoSSection(const QVector<RTPStats>& samples)
{
    QString section = "## 5. QoS Metrics (Last 10 Samples)\n\n";

    if (samples.isEmpty()) {
        section += "*No QoS samples available.*\n\n";
        return section;
    }

    // Add Buffer Health if available (from latest sample)
    const RTPStats& latest = samples.last();
    section += "### 5.1 Buffer Health (Physical Diagnosis)\n";
    section += QString("- **Virtual Watermark:** %1%\n").arg(latest.jitterMs > 0 ? "Analyzed" : "N/A"); // Placeholder for actual buffer field if added to RTPStats
    section += "\n";

    section += "### 5.2 Network Metrics Timeline\n";
    section += "| Index | Bitrate (Kbps) | Loss Rate (%) | Jitter (ms) | Decoded Frames |\n";
    section += "| :--- | :--- | :--- | :--- | :--- |\n";

    int start = qMax(0, samples.size() - 10);
    for (int i = start; i < samples.size(); ++i) {
        const RTPStats& s = samples[i];
        double lossRate = (s.totalPackets > 0) ? (double)s.lostPackets / s.totalPackets * 100.0 : 0.0;
        section += QString("| %1 | %2 | %3% | %4 | %5 |\n")
            .arg(i + 1).arg(s.bitrateKbps, 0, 'f', 1).arg(lossRate, 0, 'f', 2)
            .arg(s.jitterMs, 0, 'f', 2).arg(s.decodedFrames);
    }
    section += "\n";
    return section;
}

QString ReportExporterMd::generateExpertPacketsSection(const QVector<PacketSummary>& packets)
{
    if (packets.isEmpty()) return "";

    QString section = "## 2.1 Expert Packet Snapshot (Physical Layers)\n\n";
    section += "> **Note:** To prevent huge file size, only signaling and sampled RTP/RTCP packets are shown.\n\n";
    
    section += "| No. | Time (sec) | Protocol | Source | Destination | Info |\n";
    section += "| :--- | :--- | :--- | :--- | :--- | :--- |\n";

    int total = packets.size();
    int exportedCount = 0;

    for (int i = 0; i < total; ++i) {
        const PacketSummary& p = packets[i];
        bool isCritical = p.protocol.contains("RTSP") || p.protocol.contains("RTCP") || p.protocol.contains("SDP") || p.protocol.contains("TCP");
        
        // Sampling logic for massive data
        bool shouldExport = false;
        if (isCritical) {
            shouldExport = true;
        } else if (i < 100 || i > total - 100) { // Keep head and tail
            shouldExport = true;
        } else if (i % 500 == 0) { // Sample every 500th non-critical packet
            shouldExport = true;
        }

        if (shouldExport) {
            section += QString("| %1 | %2 | %3 | %4 | %5 | %6 |\n")
                .arg(p.frameNumber)
                .arg(p.timestamp, 0, 'f', 6)
                .arg(p.protocol)
                .arg(p.srcIp)
                .arg(p.dstIp)
                .arg(escapeMd(p.info));
            exportedCount++;
        }
    }

    section += QString("\n*Exported %1 out of %2 captured packets.*\n\n").arg(exportedCount).arg(total);
    return section;
}

QString ReportExporterMd::generateFooter()
{
    return "---\n*Generated by RTSP Analyzer v1.0*\n";
}

QString ReportExporterMd::timestampToString(qint64 timestampMs)
{
    return QString("%1.%2s").arg(timestampMs / 1000).arg(timestampMs % 1000, 3, 10, QChar('0'));
}

QString ReportExporterMd::confidenceToString(ConfidenceLevel level)
{
    switch (level) {
        case ConfidenceLevel::LevelA: return "High (Level A)";
        case ConfidenceLevel::LevelB: return "Medium (Level B)";
        case ConfidenceLevel::LevelC: return "Low (Level C)";
        default: return "Unknown";
    }
}

QString ReportExporterMd::escapeMd(const QString& text)
{
    QString escaped = text;
    escaped.replace("|", "\\|");
    return escaped;
}

QString ReportExporterMd::generateProtocolDistributionSection(const QMap<QString, double>& protocolDistribution)
{
    if (protocolDistribution.isEmpty()) return "";

    QString section = "## 6. Protocol Distribution\n\n";

    double total = 0;
    for (auto it = protocolDistribution.begin(); it != protocolDistribution.end(); ++it) {
        total += it.value();
    }

    section += "| Protocol | Count | Percentage |\n";
    section += "| :--- | :--- | :--- |\n";
    for (auto it = protocolDistribution.begin(); it != protocolDistribution.end(); ++it) {
        double pct = (total > 0) ? (it.value() / total * 100.0) : 0.0;
        section += QString("| %1 | %2 | %3% |\n")
            .arg(it.key())
            .arg(static_cast<int>(it.value()))
            .arg(pct, 0, 'f', 1);
    }
    section += "\n";
    return section;
}

} // namespace nccs
