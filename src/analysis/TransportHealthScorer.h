#pragma once

#include "RTSPDataModels.h"
#include <QString>
#include <QVector>

namespace nccs {

/**
 * @brief Transport Health Scorer
 * 
 * Evaluates the health of RTSP/RTP transport layer including packet loss,
 * jitter, RTT, and overall smoothness of the stream.
 */
class TransportHealthScorer {
public:
    TransportHealthScorer();
    ~TransportHealthScorer() = default;

    /**
     * @brief Calculate transport health score from RTP statistics
     * @param rtpStats RTP statistics
     * @param qosSamples Historical QoS samples for trend analysis
     * @return TransportHealthScore with detailed breakdown
     */
    TransportHealthScore calculateScore(
        const RTPStats& rtpStats,
        const QVector<RTPStats>& qosSamples = {}
    );

private:
    /**
     * @brief Evaluate smoothness index based on QoS stability
     */
    double evaluateSmoothnessIndex(const QVector<RTPStats>& samples);

    /**
     * @brief Calculate packet loss rate
     */
    double calculatePacketLossRate(const RTPStats& stats);

    /**
     * @brief Determine confidence level based on data quality
     */
    ConfidenceLevel determineConfidenceLevel(const RTPStats& stats, const QVector<RTPStats>& samples);

    /**
     * @brief Calculate weighted overall score
     */
    double calculateOverallScore(
        double smoothnessIndex,
        double packetLossRate,
        double jitterMs,
        double rttMs
    );

    // Scoring thresholds
    static constexpr double EXCELLENT_LOSS_RATE = 0.1;  // 0.1%
    static constexpr double GOOD_LOSS_RATE = 1.0;      // 1%
    static constexpr double ACCEPTABLE_LOSS_RATE = 3.0; // 3%

    static constexpr double EXCELLENT_JITTER = 10.0;    // 10ms
    static constexpr double GOOD_JITTER = 30.0;         // 30ms
    static constexpr double ACCEPTABLE_JITTER = 50.0;   // 50ms

    static constexpr double EXCELLENT_RTT = 50.0;        // 50ms
    static constexpr double GOOD_RTT = 100.0;           // 100ms
    static constexpr double ACCEPTABLE_RTT = 200.0;     // 200ms
};

} // namespace nccs
