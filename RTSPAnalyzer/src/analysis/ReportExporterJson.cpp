#include "ReportExporterJson.h"
#include <QJsonDocument>
#include "analysis/ScoresUpdater.h"
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QDebug>

namespace nccs {

ReportExporterJson::ReportExporterJson()
{
}

QString ReportExporterJson::exportReport(const QString& targetUrl,
                                        const QVector<SignalingRecord>& signalingRecords,
                                        const SDPInfo& sdpInfo,
                                        const QVector<RTPStats>& qosSamples,
                                        const QVector<Anomaly>& anomalies,
                                        const ComplianceScore& complianceScore,
                                        const TransportHealthScore& transportScore,
                                        const QVector<NALUInfo>& naluRecords,
                                        const QMap<QString, double>& protocolDistribution,
                                        const CodecScore& codecScore)
{
    m_lastError.clear();
    
    QJsonObject root;
    root["schema_version"] = "rtsp_report.v2";
    root["field_naming"] = "snake_case preferred; legacy camelCase fields are retained for compatibility";
    root["unit_conventions"] = QJsonObject{
        {"time_ms", "milliseconds"},
        {"time_sec", "seconds"},
        {"loss_rate_pct", "percent"},
        {"bitrate_kbps", "kilobits per second"},
        {"jitter_ms", "milliseconds"},
        {"rtt_ms", "milliseconds"},
        {"size_bytes", "bytes"}
    };
    
    // Add metadata
    root["metadata"] = exportMetadata(targetUrl);
    
    // Add signaling records
    root["signaling"] = exportSignalingRecords(signalingRecords);
    
    // Add SDP information
    root["sdp"] = exportSDPInfo(sdpInfo);
    
    // Add QoS samples
    const QJsonArray qosSamplesJson = exportQoSSamples(qosSamples);
    root["qualitySamples"] = qosSamplesJson;
    root["qos_samples"] = qosSamplesJson;
    
    // Add anomalies
    root["anomalies"] = exportAnomalies(anomalies);
    
    // Add scores
    root["scores"] = exportScores(complianceScore, transportScore, codecScore);
    
    // Add NALU records
    if (!naluRecords.isEmpty()) {
        const QJsonArray naluRecordsJson = exportNaluRecords(naluRecords);
        root["naluRecords"] = naluRecordsJson;
        root["nalu_records"] = naluRecordsJson;
    }
    // Add protocol distribution
    if (!protocolDistribution.isEmpty()) {
        const QJsonObject protocolDistributionJson = exportProtocolDistribution(protocolDistribution);
        root["protocolDistribution"] = protocolDistributionJson;
        root["protocol_distribution"] = protocolDistributionJson;
    }
    
    // Convert to JSON document
    QJsonDocument doc(root);
    
    return doc.toJson(QJsonDocument::Indented);
}

QJsonObject ReportExporterJson::exportMetadata(const QString& targetUrl)
{
    QJsonObject metadata;
    
    const QString exportedAt = QDateTime::currentDateTime().toString(Qt::ISODate);
    metadata["targetUrl"] = targetUrl;
    metadata["target_url"] = targetUrl;
    metadata["exportTime"] = exportedAt;
    metadata["exported_at"] = exportedAt;
    metadata["exporter"] = "NCCS RTSP Analysis Tool";
    metadata["version"] = "1.0.0";
    metadata["format"] = "NCCS-RTSP-Analysis-Report";
    
    return metadata;
}

QJsonArray ReportExporterJson::exportSignalingRecords(const QVector<SignalingRecord>& records)
{
    QJsonArray array;
    
    for (const auto& record : records) {
        array.append(signaliingRecordToJson(record));
    }
    
    return array;
}

QJsonObject ReportExporterJson::exportSDPInfo(const SDPInfo& sdpInfo)
{
    QJsonObject sdp;
    
    sdp["sessionName"] = sdpInfo.sessionName;
    sdp["session_name"] = sdpInfo.sessionName;
    sdp["origin"] = sdpInfo.origin;
    sdp["connectionAddr"] = sdpInfo.connectionAddr;
    sdp["connection_addr"] = sdpInfo.connectionAddr;
    sdp["hasWarnings"] = sdpInfo.hasWarnings;
    sdp["has_warnings"] = sdpInfo.hasWarnings;
    
    // Add warnings if any
    if (!sdpInfo.warnings.isEmpty()) {
        QJsonArray warningsArray;
        for (const QString& warning : sdpInfo.warnings) {
            warningsArray.append(warning);
        }
        sdp["warnings"] = warningsArray;
    }
    
    // Add media streams
    QJsonArray mediaArray;
    for (const auto& media : sdpInfo.mediaStreams) {
        mediaArray.append(sdpMediaDescToJson(media));
    }
    sdp["mediaStreams"] = mediaArray;
    sdp["media_streams"] = mediaArray;
    
    // Add session attributes
    if (!sdpInfo.attributes.isEmpty()) {
        QJsonObject attributesObj;
        for (auto it = sdpInfo.attributes.begin(); it != sdpInfo.attributes.end(); ++it) {
            attributesObj[it.key()] = it.value();
        }
        sdp["attributes"] = attributesObj;
    }
    
    // Add raw lines for reference
    if (!sdpInfo.rawLines.isEmpty()) {
        QJsonArray rawLinesArray;
        for (const QString& line : sdpInfo.rawLines) {
            rawLinesArray.append(line);
        }
        sdp["rawLines"] = rawLinesArray;
    }
    
    return sdp;
}

QJsonArray ReportExporterJson::exportQoSSamples(const QVector<RTPStats>& samples)
{
    QJsonArray array;
    
    for (const auto& sample : samples) {
        array.append(rtpStatsToJson(sample));
    }
    
    return array;
}

QJsonArray ReportExporterJson::exportAnomalies(const QVector<Anomaly>& anomalies)
{
    QJsonArray array;
    
    for (const auto& anomaly : anomalies) {
        array.append(anomalyToJson(anomaly));
    }
    
    return array;
}

QJsonObject ReportExporterJson::exportScores(const ComplianceScore& compliance, const TransportHealthScore& transport, const CodecScore& codec, const AudioScore& audio)
{
    QJsonObject scores;
    
    scores["compliance"] = complianceScoreToJson(compliance);
    scores["transport"] = transportScoreToJson(transport);
    // Add Physical Diagnosis: Virtual Buffer stats
    QJsonObject bufferStats;
    bufferStats["watermark"] = 0.0;
    bufferStats["overflows"] = 0;
    bufferStats["underflows"] = 0;
    scores["physicalBuffer"] = bufferStats;

    scores["codec"] = QJsonObject({
        {"gopStability", codec.gopStability},
        {"iFrameRatioScore", codec.iFrameRatioScore},
        {"naluCompliance", codec.naluCompliance},
        {"timingSmoothness", codec.timingSmoothness},
        {"overallScore", codec.overallScore},
        {"avgGopLengthMs", codec.avgGopSize},
        {"iToPRatio", codec.iToPRatio},
        {"missingSpsPpsCount", codec.missingSpsPpsCount}
    });
    scores["audio"] = QJsonObject({
        {"streamIntegrity", audio.streamIntegrity},
        {"syncAlignment", audio.syncAlignment},
        {"continuity", audio.continuity},
        {"overallScore", audio.overallScore},
        {"packetLossRate", audio.packetLossRate},
        {"jitterMs", audio.jitterMs},
        {"delayMs", audio.delayMs},
        {"decodedFrames", QString::number(audio.decodedFrames)},
        {"droppedBytes", QString::number(audio.droppedBytes)},
        {"backpressureEvents", QString::number(audio.backpressureEvents)},
        {"hasAudioTrack", audio.hasAudioTrack}
    });
    
    // Calculate overall score (audio is included only when a real track exists)
    const double overallScore = audio.hasAudioTrack
        ? (compliance.overallScore + transport.overallScore + codec.overallScore + audio.overallScore) / 4.0
        : (compliance.overallScore + transport.overallScore + codec.overallScore) / 3.0;
    scores["overall"] = QJsonObject({
        {"score", overallScore},
        {"grade", overallScore >= 90 ? "A" : overallScore >= 80 ? "B" : overallScore >= 70 ? "C" : overallScore >= 60 ? "D" : "F"},
        {"description", overallScore >= 90 ? QString::fromUtf8("优秀") : overallScore >= 80 ? QString::fromUtf8("良好") : overallScore >= 70 ? QString::fromUtf8("一般") : overallScore >= 60 ? QString::fromUtf8("较差") : QString::fromUtf8("失败")}
    });
    
    return scores;
}

bool ReportExporterJson::saveToFile(const QString& filePath, const QString& jsonContent)
{
    m_lastError.clear();
    
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) {
        m_lastError = QString::fromUtf8("无法打开文件进行写入: %1").arg(file.errorString());
        return false;
    }
    
    QTextStream out(&file);
    out.setEncoding(QStringConverter::Utf8);
    out << jsonContent;
    
    if (file.error() != QFile::NoError) {
        m_lastError = QString::fromUtf8("写入文件时发生错误: %1").arg(file.errorString());
        return false;
    }
    
    file.close();
    return true;
}

QString ReportExporterJson::getLastError() const
{
    return m_lastError;
}

QJsonObject ReportExporterJson::signaliingRecordToJson(const SignalingRecord& record)
{
    QJsonObject obj;
    
    obj["timestampMs"] = record.timestampMs;
    obj["timestamp_ms"] = record.timestampMs;
    obj["direction"] = record.direction;
    obj["method"] = record.method;
    obj["statusCode"] = record.statusCode;
    obj["status_code"] = record.statusCode;
    obj["latencyMs"] = record.latencyMs;
    obj["latency_ms"] = record.latencyMs;
    
    // Add headers
    if (!record.headers.isEmpty()) {
        QJsonObject headersObj;
        for (auto it = record.headers.begin(); it != record.headers.end(); ++it) {
            headersObj[it.key()] = it.value();
        }
        obj["headers"] = headersObj;
    }
    
    // Add raw body if present
    if (!record.rawBody.isEmpty()) {
        obj["rawBody"] = QString::fromUtf8(record.rawBody.toBase64());
        obj["bodyEncoding"] = "base64";
    }
    
    return obj;
}

QJsonObject ReportExporterJson::sdpMediaDescToJson(const SDPMediaDesc& media)
{
    QJsonObject obj;
    
    obj["mediaType"] = media.mediaType;
    obj["media_type"] = media.mediaType;
    obj["payloadType"] = media.payloadType;
    obj["payload_type"] = media.payloadType;
    obj["codec"] = media.codec;
    obj["clockRate"] = media.clockRate;
    obj["clock_rate_hz"] = media.clockRate;
    
    if (!media.profileLevelId.isEmpty()) {
        obj["profileLevelId"] = media.profileLevelId;
        obj["profile_level_id"] = media.profileLevelId;
    }
    
    if (!media.spropParameterSets.isEmpty()) {
        obj["spropParameterSets"] = media.spropParameterSets;
        obj["sprop_parameter_sets"] = media.spropParameterSets;
    }
    
    // Add media attributes
    if (!media.attributes.isEmpty()) {
        QJsonObject attributesObj;
        for (auto it = media.attributes.begin(); it != media.attributes.end(); ++it) {
            attributesObj[it.key()] = it.value();
        }
        obj["attributes"] = attributesObj;
    }
    
    return obj;
}

QJsonObject ReportExporterJson::rtpStatsToJson(const RTPStats& stats)
{
    QJsonObject obj;
    
    obj["timestampMs"] = timestampToString(stats.lastNTPTimestampMs);
    obj["timestamp_ms"] = timestampToString(stats.lastNTPTimestampMs);
    obj["totalPackets"] = static_cast<qint64>(stats.totalPackets);
    obj["total_packets"] = static_cast<qint64>(stats.totalPackets);
    obj["lostPackets"] = static_cast<qint64>(stats.lostPackets);
    obj["lost_packets"] = static_cast<qint64>(stats.lostPackets);
    obj["disorderedPackets"] = static_cast<qint64>(stats.disorderedPackets);
    obj["disordered_packets"] = static_cast<qint64>(stats.disorderedPackets);
    const double lossRatePct = stats.totalPackets > 0 ? (stats.lostPackets * 100.0 / stats.totalPackets) : 0.0;
    obj["packetLossRate"] = lossRatePct;
    obj["rtp_loss_rate_pct"] = lossRatePct;
    obj["jitterMs"] = stats.jitterMs;
    obj["jitter_ms"] = stats.jitterMs;
    obj["bitrateKbps"] = stats.bitrateKbps;
    obj["bitrate_kbps"] = stats.bitrateKbps;
    obj["rttMs"] = stats.rttMs;
    obj["rtt_ms"] = stats.rttMs;
    obj["iFrameInterval"] = static_cast<int>(stats.iFrameInterval);
    obj["iframe_interval_ms"] = static_cast<int>(stats.iFrameInterval);
    
    return obj;
}

QJsonObject ReportExporterJson::anomalyToJson(const Anomaly& anomaly)
{
    QJsonObject obj;
    
    obj["id"] = anomaly.id;
    obj["severity"] = anomaly.severity;
    obj["category"] = anomaly.category;
    obj["description"] = anomaly.description;
    obj["suggestion"] = anomaly.suggestion;
    obj["timestampMs"] = anomaly.timestampMs;
    
    if (!anomaly.rfcReference.isEmpty()) {
        obj["rfcReference"] = anomaly.rfcReference;
    }
    
    return obj;
}

QJsonObject ReportExporterJson::complianceScoreToJson(const ComplianceScore& score)
{
    QJsonObject obj;
    
    obj["rfcCompliance"] = score.rfcCompliance;
    obj["rfc_compliance"] = score.rfcCompliance;
    obj["sdpStandard"] = score.sdpStandard;
    obj["sdp_standard"] = score.sdpStandard;
    obj["rtpCompliance"] = score.rtpCompliance;
    obj["rtp_compliance"] = score.rtpCompliance;
    obj["timingCorrectness"] = score.timingCorrectness;
    obj["timing_correctness"] = score.timingCorrectness;
    obj["errorHandling"] = score.errorHandling;
    obj["error_handling"] = score.errorHandling;
    obj["overallScore"] = score.overallScore;
    obj["overall_score"] = score.overallScore;
    
    // Add confidence levels
    QJsonObject confidenceObj;
    for (auto it = score.confidenceLevels.begin(); it != score.confidenceLevels.end(); ++it) {
        confidenceObj[it.key()] = confidenceLevelToString(it.value());
    }
    obj["confidenceLevels"] = confidenceObj;
    
    // Add deduction details
    if (!score.deductionDetails.isEmpty()) {
        QJsonObject deductionsObj;
        for (auto it = score.deductionDetails.begin(); it != score.deductionDetails.end(); ++it) {
            deductionsObj[it.key()] = it.value();
        }
        obj["deductionDetails"] = deductionsObj;
    }
    
    return obj;
}

QJsonObject ReportExporterJson::transportScoreToJson(const TransportHealthScore& score)
{
    QJsonObject obj;
    
    obj["smoothnessIndex"] = score.smoothnessIndex;
    obj["smoothness_index"] = score.smoothnessIndex;
    obj["packetLossRate"] = score.packetLossRate;
    obj["packet_loss_rate_pct"] = score.packetLossRate;
    obj["jitterMs"] = score.jitterMs;
    obj["jitter_ms"] = score.jitterMs;
    obj["rttMs"] = score.rttMs;
    obj["rtt_ms"] = score.rttMs;
    obj["overallScore"] = score.overallScore;
    obj["overall_score"] = score.overallScore;
    
    QString confStr = confidenceLevelToString(score.confidence);
    obj["confidence"] = confStr;
    
    return obj;
}

QString ReportExporterJson::confidenceLevelToString(ConfidenceLevel level)
{
    switch (level) {
        case ConfidenceLevel::LevelA: return QString::fromUtf8("LevelA");
        case ConfidenceLevel::LevelB: return QString::fromUtf8("LevelB");
        case ConfidenceLevel::LevelC: return QString::fromUtf8("LevelC");
        default: return QString::fromUtf8("Unknown");
    }
}

QString ReportExporterJson::timestampToString(qint64 timestampMs)
{
    if (timestampMs <= 0) {
        return "0";
    }
    return QString::number(timestampMs);
}

QJsonArray ReportExporterJson::exportNaluRecords(const QVector<NALUInfo>& naluRecords)
{
    QJsonArray array;

    for (const auto& nalu : naluRecords) {
        QJsonObject obj;
        obj["typeName"] = nalu.typeName;
        obj["type_name"] = nalu.typeName;
        obj["size"] = nalu.size;
        obj["size_bytes"] = nalu.size;
        obj["timestampMs"] = nalu.timestampMs;
        obj["timestamp_ms"] = nalu.timestampMs;
        obj["isKeyFrame"] = nalu.isKeyFrame;
        obj["is_keyframe"] = nalu.isKeyFrame;

        if (!nalu.payload.isEmpty()) {
            obj["payload"] = QString(nalu.payload.toBase64());
        }

        // Type enum as string
        switch (nalu.type) {
            case NALUType::SPS: obj["type"] = "SPS"; break;
            case NALUType::PPS: obj["type"] = "PPS"; break;
            case NALUType::VPS: obj["type"] = "VPS"; break;
            case NALUType::IDR: obj["type"] = "IDR"; break;
            case NALUType::Slice: obj["type"] = "Slice"; break;
            case NALUType::P_Slice: obj["type"] = "P_Slice"; break;
            case NALUType::B_Slice: obj["type"] = "B_Slice"; break;
            case NALUType::SEI: obj["type"] = "SEI"; break;
            default: obj["type"] = "Other"; break;
        }

        array.append(obj);
    }

    return array;
}

QJsonObject ReportExporterJson::exportProtocolDistribution(const QMap<QString, double>& protocolDistribution)
{
    QJsonObject obj;

    double total = 0;
    for (auto it = protocolDistribution.begin(); it != protocolDistribution.end(); ++it) {
        total += it.value();
    }

    for (auto it = protocolDistribution.begin(); it != protocolDistribution.end(); ++it) {
        double pct = (total > 0) ? (it.value() / total * 100.0) : 0.0;
        obj[it.key()] = QJsonObject({
            {"count", it.value()},
            {"percentage", pct}
        });
    }

    return obj;
}

} // namespace nccs
