#include "ComplianceScorer.h"
#include <algorithm>
#include <cmath>

namespace nccs {

namespace {

QString headerValue(const QMap<QString, QString>& headers, const QString& name)
{
    const QString lowered = name.toLower();
    for (auto it = headers.begin(); it != headers.end(); ++it) {
        if (it.key().toLower() == lowered) {
            return it.value();
        }
    }
    return {};
}

bool hasHeader(const QMap<QString, QString>& headers, const QString& name)
{
    return !headerValue(headers, name).isEmpty();
}

} // namespace

ComplianceScorer::ComplianceScorer() = default;

ComplianceScore ComplianceScorer::calculateScore(
    const QVector<SignalingRecord>& signalingRecords,
    const SDPInfo& sdpInfo,
    const QVector<Anomaly>& anomalies)
{
    ComplianceScore score;

    // Evaluate each component
    score.rfcCompliance = evaluateRFCCompliance(signalingRecords, score);
    score.sdpStandard = evaluateSDPStandard(sdpInfo, score);
    score.rtpCompliance = evaluateAnomalies(anomalies, score);
    score.timingCorrectness = evaluateTimingCorrectness(signalingRecords);
    score.errorHandling = evaluateErrorHandling(signalingRecords);

    // Calculate weighted overall score
    score.overallScore = calculateOverallScore(
        score.rfcCompliance,
        score.sdpStandard,
        score.rtpCompliance,
        score.timingCorrectness,
        score.errorHandling
    );

    return score;
}

double ComplianceScorer::evaluateRFCCompliance(const QVector<SignalingRecord>& records, ComplianceScore& cs)
{
    if (records.isEmpty()) {
        return 0.0;
    }

    double score = 100.0;
    bool hasOptions = false;
    bool hasDescribe = false;
    bool hasSetup = false;
    bool hasPlay = false;
    bool hasTeardown = false;
    bool hasSessionId = false;
    bool hasTransportHeader = false;
    bool hasDescribeSdp = false;
    bool hasCSeq = true;
    bool validStatusCodes = true;

    for (const auto& record : records) {
        // Check for required methods
        if (record.method == "OPTIONS") hasOptions = true;
        if (record.method == "DESCRIBE") hasDescribe = true;
        if (record.method == "SETUP") hasSetup = true;
        if (record.method == "PLAY") hasPlay = true;
        if (record.method == "TEARDOWN") hasTeardown = true;

        // Check for Session header
        if (hasHeader(record.headers, "Session")) hasSessionId = true;
        if (record.method == "SETUP" && hasHeader(record.headers, "Transport")) hasTransportHeader = true;
        if (headerValue(record.headers, "Content-Type").contains("application/sdp", Qt::CaseInsensitive) || !record.rawBody.isEmpty()) {
            hasDescribeSdp = true;
        }

        // Check for CSeq header
        if (!hasHeader(record.headers, "CSeq")) hasCSeq = false;

        // Check status codes
        if (record.statusCode != 0) {
            // Valid status codes are 1xx, 2xx, 3xx, 4xx, 5xx
            if (record.statusCode < 100 || record.statusCode >= 600) {
                validStatusCodes = false;
            }
        }
    }

    // Deductions
    if (!hasOptions) {
        score -= 10.0;
        addDeduction(cs, "RFC Compliance", "Missing OPTIONS method (RFC 2326 10.1)", 10.0, ConfidenceLevel::LevelA);
    }
    if (!hasDescribe) {
        score -= 15.0;
        addDeduction(cs, "RFC Compliance", "Missing DESCRIBE method (RFC 2326 10.2)", 15.0, ConfidenceLevel::LevelA);
    }
    if (!hasSetup) {
        score -= 20.0;
        addDeduction(cs, "RFC Compliance", "Missing SETUP method (RFC 2326 10.4)", 20.0, ConfidenceLevel::LevelA);
    }
    if (!hasPlay) {
        score -= 15.0;
        addDeduction(cs, "RFC Compliance", "Missing PLAY method (RFC 2326 10.5)", 15.0, ConfidenceLevel::LevelA);
    }
    if (!hasTransportHeader) {
        score -= 10.0;
        addDeduction(cs, "RFC Compliance", "Missing Transport header on SETUP (RFC 2326 12.39)", 10.0, ConfidenceLevel::LevelA);
    }
    if (hasDescribe && !hasDescribeSdp) {
        score -= 10.0;
        addDeduction(cs, "RFC Compliance", "DESCRIBE did not yield SDP evidence (RFC 2326 10.2)", 10.0, ConfidenceLevel::LevelB);
    }
    if (!hasTeardown) {
        score -= 5.0; // Optional but good practice
        addDeduction(cs, "RFC Compliance", "Missing TEARDOWN method (recommended)", 5.0, ConfidenceLevel::LevelB);
    }
    if (!hasSessionId) {
        score -= 20.0;
        addDeduction(cs, "RFC Compliance", "Missing Session header (RFC 2326 12.37)", 20.0, ConfidenceLevel::LevelA);
    }
    if (!hasCSeq) {
        score -= 25.0;
        addDeduction(cs, "RFC Compliance", "Missing CSeq header (RFC 2326 12.17)", 25.0, ConfidenceLevel::LevelA);
    }
    if (!validStatusCodes) {
        score -= 20.0;
        addDeduction(cs, "RFC Compliance", "Invalid RTSP status code (must be 1xx-5xx)", 20.0, ConfidenceLevel::LevelA);
    }

    return std::max(0.0, score);
}

double ComplianceScorer::evaluateSDPStandard(const SDPInfo& sdpInfo, ComplianceScore& cs)
{
    if (sdpInfo.rawLines.isEmpty()) {
        return 0.0;
    }

    double score = 100.0;

    // Check for required SDP fields
    bool hasVersion = false;
    bool hasOrigin = false;
    bool hasSessionName = false;
    bool hasConnection = false;
    bool hasTiming = false;
    bool hasMedia = false;

    for (const QString& line : sdpInfo.rawLines) {
        if (line.startsWith("v=")) hasVersion = true;
        if (line.startsWith("o=")) hasOrigin = true;
        if (line.startsWith("s=")) hasSessionName = true;
        if (line.startsWith("c=")) hasConnection = true;
        if (line.startsWith("t=")) hasTiming = true;
        if (line.startsWith("m=")) hasMedia = true;
    }

    // Deductions
    if (!hasVersion) { score -= 20.0; addDeduction(cs, "SDP Standard", "Missing v= line (RFC 4566 5.1)", 20.0, ConfidenceLevel::LevelA); }
    if (!hasOrigin) { score -= 15.0; addDeduction(cs, "SDP Standard", "Missing o= line (RFC 4566 5.2)", 15.0, ConfidenceLevel::LevelA); }
    if (!hasSessionName) { score -= 10.0; addDeduction(cs, "SDP Standard", "Missing s= line (RFC 4566 5.3)", 10.0, ConfidenceLevel::LevelA); }
    if (!hasConnection) { score -= 15.0; addDeduction(cs, "SDP Standard", "Missing c= line (RFC 4566 5.7)", 15.0, ConfidenceLevel::LevelA); }
    if (!hasTiming) { score -= 15.0; addDeduction(cs, "SDP Standard", "Missing t= line (RFC 4566 5.9)", 15.0, ConfidenceLevel::LevelA); }
    if (!hasMedia) { score -= 25.0; addDeduction(cs, "SDP Standard", "Missing m= media description (RFC 4566 5.14)", 25.0, ConfidenceLevel::LevelA); }

    // Check media streams
    if (!sdpInfo.mediaStreams.isEmpty()) {
        for (const auto& media : sdpInfo.mediaStreams) {
            if (media.payloadType == 0) {
                score -= 10.0;
                addDeduction(cs, "SDP Standard", "Invalid payload type (PT=0 reserved for PCMU)", 10.0, ConfidenceLevel::LevelA);
            }
            if (media.clockRate == 0) {
                score -= 10.0;
                addDeduction(cs, "SDP Standard", "Missing clock rate in rtpmap", 10.0, ConfidenceLevel::LevelA);
            }
            if (media.controlUrl.isEmpty()) {
                score -= 10.0;
                addDeduction(cs, "SDP Standard", QString("Missing a=control for %1 media").arg(media.mediaType), 10.0, ConfidenceLevel::LevelA);
            }
            if (!media.transport.startsWith("RTP/AVP", Qt::CaseInsensitive) &&
                !media.transport.startsWith("RTP/SAVP", Qt::CaseInsensitive) &&
                !media.transport.startsWith("RTP/AVPF", Qt::CaseInsensitive) &&
                !media.transport.startsWith("RTP/SAVPF", Qt::CaseInsensitive)) {
                score -= 10.0;
                addDeduction(cs, "SDP Standard", QString("Unexpected RTP transport profile for %1 media").arg(media.mediaType), 10.0, ConfidenceLevel::LevelB);
            }
            if (media.mediaType.compare("video", Qt::CaseInsensitive) == 0 && media.clockRate != 90000) {
                score -= 10.0;
                addDeduction(cs, "SDP Standard", QString("Video media clock rate is not 90000 for codec %1").arg(media.codec), 10.0, ConfidenceLevel::LevelA);
            }
            if (media.codec.compare("H264", Qt::CaseInsensitive) == 0 && media.spropParameterSets.isEmpty()) {
                score -= 10.0;
                addDeduction(cs, "SDP Standard", "H.264 SDP missing sprop-parameter-sets", 10.0, ConfidenceLevel::LevelB);
            }
            if ((media.codec.compare("H265", Qt::CaseInsensitive) == 0 ||
                 media.codec.compare("HEVC", Qt::CaseInsensitive) == 0) &&
                (!media.attributes.contains("sprop-vps") ||
                 !media.attributes.contains("sprop-sps") ||
                 !media.attributes.contains("sprop-pps"))) {
                score -= 10.0;
                addDeduction(cs, "SDP Standard", "H.265 SDP missing sprop-vps/sprop-sps/sprop-pps", 10.0, ConfidenceLevel::LevelB);
            }
        }
    }

    return std::max(0.0, score);
}

double ComplianceScorer::evaluateAnomalies(const QVector<Anomaly>& anomalies, ComplianceScore& cs)
{
    double score = 100.0;
    
    for (const auto& anomaly : anomalies) {
        double deduct = 0.0;
        if (anomaly.severity == "error") {
            deduct = 10.0;
        } else if (anomaly.severity == "warning") {
            deduct = 5.0;
        }
        
        if (deduct > 0) {
            score -= deduct;
            addDeduction(cs, "Protocol Anomaly", QString("%1: %2").arg(anomaly.id, anomaly.description), deduct, ConfidenceLevel::LevelA);
        }
    }
    
    return std::max(0.0, score);
}

double ComplianceScorer::evaluateTimingCorrectness(const QVector<SignalingRecord>& records)
{
    if (records.isEmpty()) {
        return 0.0;
    }

    double score = 100.0;
    double totalLatency = 0.0;
    int latencyCount = 0;
    bool hasTimingIssues = false;

    for (const auto& record : records) {
        if (record.latencyMs > 0) {
            totalLatency += record.latencyMs;
            latencyCount++;

            // High latency penalty
            if (record.latencyMs > 1000) {
                score -= 5.0;
                hasTimingIssues = true;
            } else if (record.latencyMs > 500) {
                score -= 2.0;
            }
        }
    }

    // Average latency check
    if (latencyCount > 0) {
        double avgLatency = totalLatency / latencyCount;
        if (avgLatency > 200) {
            score -= 10.0;
        } else if (avgLatency > 100) {
            score -= 5.0;
        }
    }

    // Check CSeq monotonicity
    int lastCSeq = -1;
    for (const auto& record : records) {
        if (record.headers.contains("CSeq")) {
            int cSeq = record.headers["CSeq"].toInt();
            if (lastCSeq >= 0 && cSeq <= lastCSeq) {
                score -= 5.0;
                hasTimingIssues = true;
            }
            lastCSeq = cSeq;
        }
    }

    return std::max(0.0, score);
}

double ComplianceScorer::evaluateErrorHandling(const QVector<SignalingRecord>& records)
{
    if (records.isEmpty()) {
        return 0.0;
    }

    double score = 100.0;
    int errorCount = 0;
    int clientErrorCount = 0;
    int serverErrorCount = 0;

    for (const auto& record : records) {
        if (record.statusCode >= 400) {
            errorCount++;
            if (record.statusCode >= 400 && record.statusCode < 500) {
                clientErrorCount++;
            } else if (record.statusCode >= 500) {
                serverErrorCount++;
            }
        }
    }

    // Deductions based on error rate
    double errorRate = (errorCount * 100.0) / records.size();
    score -= errorRate * 1.5;

    // Server errors are worse
    score -= serverErrorCount * 5.0;

    // Check for error recovery (retry with same CSeq after error)
    QMap<QString, int> cSeqErrors;
    for (const auto& record : records) {
        if (record.headers.contains("CSeq") && record.statusCode >= 400) {
            QString cSeq = record.headers["CSeq"];
            cSeqErrors[cSeq]++;
        }
    }

    for (auto it = cSeqErrors.begin(); it != cSeqErrors.end(); ++it) {
        if (it.value() > 2) {
            score -= 5.0; // No recovery after multiple retries
        }
    }

    return std::max(0.0, score);
}

double ComplianceScorer::calculateOverallScore(
    double rfcCompliance,
    double sdpStandard,
    double rtpCompliance,
    double timingCorrectness,
    double errorHandling)
{
    double weightedScore = 
        rfcCompliance * RFC_WEIGHT +
        sdpStandard * SDP_WEIGHT +
        rtpCompliance * RTP_WEIGHT +
        timingCorrectness * TIMING_WEIGHT +
        errorHandling * ERROR_WEIGHT;

    return weightedScore;
}

void ComplianceScorer::addDeduction(ComplianceScore& score, const QString& category,
                                     const QString& reason, double deduction, ConfidenceLevel confidence)
{
    QString key = QString("%1: %2").arg(category, reason);
    score.deductionDetails[key] = QString("Deduction %1 points").arg(deduction);
    score.confidenceLevels[key] = confidence;
}

} // namespace nccs
