#include "ReportExporterJson.h"
#include <QJsonDocument>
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
    
    // Add metadata
    root["metadata"] = exportMetadata(targetUrl);
    
    // Add signaling records
    root["signaling"] = exportSignalingRecords(signalingRecords);
    
    // Add SDP information
    root["sdp"] = exportSDPInfo(sdpInfo);
    
    // Add QoS samples
    root["qualitySamples"] = exportQoSSamples(qosSamples);
    
    // Add anomalies
    root["anomalies"] = exportAnomalies(anomalies);
    
    // Add scores
    root["scores"] = exportScores(complianceScore, transportScore, codecScore);
    
    // Add NALU records
    if (!naluRecords.isEmpty()) {
        root["naluRecords"] = exportNaluRecords(naluRecords);
    }
    // Add protocol distribution
    if (!protocolDistribution.isEmpty()) {
        root["protocolDistribution"] = exportProtocolDistribution(protocolDistribution);
    }
    
    // Convert to JSON document
    QJsonDocument doc(root);
    
    return doc.toJson(QJsonDocument::Indented);
}

QJsonObject ReportExporterJson::exportMetadata(const QString& targetUrl)
{
    QJsonObject metadata;
    
    metadata["targetUrl"] = targetUrl;
    metadata["exportTime"] = QDateTime::currentDateTime().toString(Qt::ISODate);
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
    sdp["origin"] = sdpInfo.origin;
    sdp["connectionAddr"] = sdpInfo.connectionAddr;
    sdp["hasWarnings"] = sdpInfo.hasWarnings;
    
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

QJsonObject ReportExporterJson::exportScores(const ComplianceScore& compliance, const TransportHealthScore& transport, const CodecScore& codec)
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
    
    // Calculate overall score (simple average)
    double overallScore = (compliance.overallScore + transport.overallScore + codec.overallScore) / 3.0;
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
    obj["direction"] = record.direction;
    obj["method"] = record.method;
    obj["statusCode"] = record.statusCode;
    obj["latencyMs"] = record.latencyMs;
    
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
    obj["payloadType"] = media.payloadType;
    obj["codec"] = media.codec;
    obj["clockRate"] = media.clockRate;
    
    if (!media.profileLevelId.isEmpty()) {
        obj["profileLevelId"] = media.profileLevelId;
    }
    
    if (!media.spropParameterSets.isEmpty()) {
        obj["spropParameterSets"] = media.spropParameterSets;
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
    obj["totalPackets"] = static_cast<qint64>(stats.totalPackets);
    obj["lostPackets"] = static_cast<qint64>(stats.lostPackets);
    obj["disorderedPackets"] = static_cast<qint64>(stats.disorderedPackets);
    obj["packetLossRate"] = stats.totalPackets > 0 ? (stats.lostPackets * 100.0 / stats.totalPackets) : 0.0;
    obj["jitterMs"] = stats.jitterMs;
    obj["bitrateKbps"] = stats.bitrateKbps;
    obj["rttMs"] = stats.rttMs;
    obj["iFrameInterval"] = static_cast<int>(stats.iFrameInterval);
    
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
    obj["sdpStandard"] = score.sdpStandard;
    obj["rtpCompliance"] = score.rtpCompliance;
    obj["timingCorrectness"] = score.timingCorrectness;
    obj["errorHandling"] = score.errorHandling;
    obj["overallScore"] = score.overallScore;
    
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
    obj["packetLossRate"] = score.packetLossRate;
    obj["jitterMs"] = score.jitterMs;
    obj["rttMs"] = score.rttMs;
    obj["overallScore"] = score.overallScore;
    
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
        obj["size"] = nalu.size;
        obj["timestampMs"] = nalu.timestampMs;
        obj["isKeyFrame"] = nalu.isKeyFrame;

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
