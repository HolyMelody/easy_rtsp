#pragma once

#include "RTSPDataModels.h"
#include <QString>
#include <QVector>

namespace nccs {

/**
 * @brief RTSP Protocol Compliance Scorer
 * 
 * Evaluates RTSP protocol compliance based on RFC 2326, SDP standards,
 * and RTP compliance. Provides detailed deduction information for each
 * scoring criterion.
 */
class ComplianceScorer {
public:
    ComplianceScorer();
    ~ComplianceScorer() = default;

    /**
     * @brief Calculate overall compliance score from signaling records and SDP info
     * @param signalingRecords All captured signaling records
     * @param sdpInfo Parsed SDP information
     * @param rtpStats RTP statistics
     * @return ComplianceScore with detailed breakdown
     */
    ComplianceScore calculateScore(
        const QVector<SignalingRecord>& signalingRecords,
        const SDPInfo& sdpInfo,
        const QVector<Anomaly>& anomalies
    );

private:
    /**
     * @brief Evaluate RFC 2326 compliance
     */
    double evaluateRFCCompliance(const QVector<SignalingRecord>& records, ComplianceScore& score);

    /**
     * @brief Evaluate SDP standard compliance
     */
    double evaluateSDPStandard(const SDPInfo& sdpInfo, ComplianceScore& score);

    /**
     * @brief Evaluate protocol anomalies
     */
    double evaluateAnomalies(const QVector<Anomaly>& anomalies, ComplianceScore& score);

    /**
     * @brief Evaluate timing correctness
     */
    double evaluateTimingCorrectness(const QVector<SignalingRecord>& records);

    /**
     * @brief Evaluate error handling
     */
    double evaluateErrorHandling(const QVector<SignalingRecord>& records);

    /**
     * @brief Calculate weighted overall score
     */
    double calculateOverallScore(
        double rfcCompliance,
        double sdpStandard,
        double rtpCompliance,
        double timingCorrectness,
        double errorHandling
    );

    /**
     * @brief Add deduction detail
     */
    void addDeduction(ComplianceScore& score, const QString& category, 
                      const QString& reason, double deduction, ConfidenceLevel confidence);

    // Scoring weights
    static constexpr double RFC_WEIGHT = 0.30;
    static constexpr double SDP_WEIGHT = 0.20;
    static constexpr double RTP_WEIGHT = 0.20;
    static constexpr double TIMING_WEIGHT = 0.15;
    static constexpr double ERROR_WEIGHT = 0.15;
};

} // namespace nccs
