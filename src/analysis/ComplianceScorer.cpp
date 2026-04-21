#include "ComplianceScorer.h"
#include <algorithm>
#include <cmath>

namespace nccs {

ComplianceScorer::ComplianceScorer() = default;

ComplianceScore ComplianceScorer::calculateScore(
    const QVector<SignalingRecord>& signalingRecords,
    const SDPInfo& sdpInfo,
    const RTPStats& rtpStats)
{
    ComplianceScore score;

    // Evaluate each component
    score.rfcCompliance = evaluateRFCCompliance(signalingRecords);
    score.sdpStandard = evaluateSDPStandard(sdpInfo);
    score.rtpCompliance = evaluateRTPCompliance(rtpStats);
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

double ComplianceScorer::evaluateRFCCompliance(const QVector<SignalingRecord>& records)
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
        if (record.headers.contains("Session")) hasSessionId = true;

        // Check for CSeq header
        if (!record.headers.contains("CSeq")) hasCSeq = false;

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
    }
    if (!hasDescribe) {
        score -= 15.0;
    }
    if (!hasSetup) {
        score -= 20.0;
    }
    if (!hasPlay) {
        score -= 15.0;
    }
    if (!hasTeardown) {
        score -= 5.0; // Optional but good practice
    }
    if (!hasSessionId) {
        score -= 20.0;
    }
    if (!hasCSeq) {
        score -= 25.0;
    }
    if (!validStatusCodes) {
        score -= 20.0;
    }

    return std::max(0.0, score);
}

double ComplianceScorer::evaluateSDPStandard(const SDPInfo& sdpInfo)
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
    if (!hasVersion) score -= 20.0;
    if (!hasOrigin) score -= 15.0;
    if (!hasSessionName) score -= 10.0;
    if (!hasConnection) score -= 15.0;
    if (!hasTiming) score -= 15.0;
    if (!hasMedia) score -= 25.0;

    // Check media streams
    if (!sdpInfo.mediaStreams.isEmpty()) {
        for (const auto& media : sdpInfo.mediaStreams) {
            if (media.payloadType == 0) {
                score -= 10.0; // Invalid payload type
            }
            if (media.clockRate == 0) {
                score -= 10.0; // Missing clock rate
            }
        }
    }

    return std::max(0.0, score);
}

double ComplianceScorer::evaluateRTPCompliance(const RTPStats& stats)
{
    if (stats.totalPackets == 0) {
        return 0.0;
    }

    double score = 100.0;

    // Packet loss deduction
    double lossRate = (stats.lostPackets * 100.0) / stats.totalPackets;
    score -= lossRate * 2.0; // 1% loss = 2 point deduction

    // Disordered packets deduction
    double disorderRate = (stats.disorderedPackets * 100.0) / stats.totalPackets;
    score -= disorderRate * 1.0;

    // Jitter deduction
    if (stats.jitterMs > 100) {
        score -= std::min(30.0, (stats.jitterMs - 100) * 0.5);
    }

    // RTT deduction
    if (stats.rttMs > 500) {
        score -= std::min(20.0, (stats.rttMs - 500) * 0.1);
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
