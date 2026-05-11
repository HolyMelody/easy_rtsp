#include "TransportHealthScorer.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace nccs {

TransportHealthScorer::TransportHealthScorer() = default;

TransportHealthScore TransportHealthScorer::calculateScore(
    const QVector<RTPStats>& qosSamples)
{
    TransportHealthScore score;

    if (qosSamples.isEmpty()) {
        score.overallScore = 0.0;
        score.packetLossRate = 0.0;
        score.jitterMs = 0.0;
        score.rttMs = 0.0;
        score.smoothnessIndex = 0.0;
        score.confidence = ConfidenceLevel::LevelC;
        return score;
    }

    const RTPStats& latestStats = qosSamples.last();

    // If no RTP packets received, return 0 score immediately
    if (latestStats.totalPackets == 0) {
        score.overallScore = 0.0;
        score.packetLossRate = 0.0;
        score.jitterMs = 0.0;
        score.rttMs = 0.0;
        score.smoothnessIndex = 0.0;
        score.confidence = ConfidenceLevel::LevelC;
        return score;
    }

    // Calculate individual metrics
    score.packetLossRate = calculatePacketLossRate(latestStats);
    score.jitterMs = latestStats.jitterMs;
    score.rttMs = latestStats.rttMs;
    score.bitrateKbps = latestStats.bitrateKbps;
    score.lostPackets = latestStats.lostPackets;

    // Evaluate smoothness index if we have historical samples
    if (qosSamples.size() > 1) {
        score.smoothnessIndex = evaluateSmoothnessIndex(qosSamples);
    } else {
        // Default smoothness based on current jitter
        if (latestStats.jitterMs < EXCELLENT_JITTER) {
            score.smoothnessIndex = 100.0;
        } else if (latestStats.jitterMs < GOOD_JITTER) {
            score.smoothnessIndex = 80.0;
        } else if (latestStats.jitterMs < ACCEPTABLE_JITTER) {
            score.smoothnessIndex = 60.0;
        } else {
            score.smoothnessIndex = 40.0;
        }
    }

    // Determine confidence level
    score.confidence = determineConfidenceLevel(latestStats, qosSamples);

    // Calculate weighted overall score
    score.overallScore = calculateOverallScore(
        score.smoothnessIndex,
        score.packetLossRate,
        score.jitterMs,
        score.rttMs
    );

    // Apply confidence penalty: if data is insufficient (Level C), significantly reduce score
    if (score.confidence == ConfidenceLevel::LevelC) {
        score.overallScore = score.overallScore * 0.3; // Reduce to 30% when data is insufficient
    } else if (score.confidence == ConfidenceLevel::LevelB) {
        score.overallScore = score.overallScore * 0.7; // Reduce to 70% when data is limited
    }

    return score;
}

double TransportHealthScorer::evaluateSmoothnessIndex(const QVector<RTPStats>& samples)
{
    if (samples.size() < 2) {
        return 100.0;
    }

    // Calculate variance in bitrate and jitter
    QVector<double> bitrates;
    QVector<double> jitters;

    for (const auto& sample : samples) {
        bitrates.append(sample.bitrateKbps);
        jitters.append(sample.jitterMs);
    }

    // Calculate mean
    double meanBitrate = std::accumulate(bitrates.begin(), bitrates.end(), 0.0) / bitrates.size();
    double meanJitter = std::accumulate(jitters.begin(), jitters.end(), 0.0) / jitters.size();

    // Calculate variance
    double varianceBitrate = 0.0;
    double varianceJitter = 0.0;

    for (double bitrate : bitrates) {
        varianceBitrate += std::pow(bitrate - meanBitrate, 2);
    }
    varianceBitrate /= bitrates.size();

    for (double jitter : jitters) {
        varianceJitter += std::pow(jitter - meanJitter, 2);
    }
    varianceJitter /= jitters.size();

    // Calculate coefficient of variation (CV)
    double cvBitrate = meanBitrate > 0 ? std::sqrt(varianceBitrate) / meanBitrate : 0.0;
    double cvJitter = meanJitter > 0 ? std::sqrt(varianceJitter) / meanJitter : 0.0;

    // Smoothness score based on stability (lower CV = higher smoothness)
    double smoothnessScore = 100.0 - (cvBitrate * 50.0 + cvJitter * 50.0);

    return std::max(0.0, std::min(100.0, smoothnessScore));
}

double TransportHealthScorer::calculatePacketLossRate(const RTPStats& stats)
{
    // Prefer VLC-style demux-level loss rate (more accurate, like VLC's statistics)
    if (stats.demuxedPackets > 0) {
        return (stats.demuxLostPackets * 100.0) / stats.demuxedPackets;
    }

    // Fallback: frame-rate-based estimation
    if (stats.totalPackets == 0) {
        return 0.0;
    }

    // totalPackets counts video frames, lostPackets counts estimated RTP packets.
    // Convert to consistent basis: each frame ≈ 20 RTP packets.
    const quint64 estimatedTotalRtp = stats.totalPackets * 20;
    return (stats.lostPackets * 100.0) / estimatedTotalRtp;
}

ConfidenceLevel TransportHealthScorer::determineConfidenceLevel(
    const RTPStats& stats,
    const QVector<RTPStats>& samples)
{
    // Level A: Sufficient data and stable metrics
    if (stats.totalPackets > 1000 && samples.size() >= 10) {
        return ConfidenceLevel::LevelA;
    }

    // Level B: Some data but limited samples
    if (stats.totalPackets > 100 && samples.size() >= 3) {
        return ConfidenceLevel::LevelB;
    }

    // Level C: Insufficient data
    return ConfidenceLevel::LevelC;
}

double TransportHealthScorer::calculateOverallScore(
    double smoothnessIndex,
    double packetLossRate,
    double jitterMs,
    double rttMs)
{
    double score = 100.0;

    // Packet loss penalty (most important)
    if (packetLossRate <= EXCELLENT_LOSS_RATE) {
        // No penalty for excellent loss rate
    } else if (packetLossRate <= GOOD_LOSS_RATE) {
        score -= (packetLossRate - EXCELLENT_LOSS_RATE) * 10.0;
    } else if (packetLossRate <= ACCEPTABLE_LOSS_RATE) {
        score -= (GOOD_LOSS_RATE - EXCELLENT_LOSS_RATE) * 10.0;
        score -= (packetLossRate - GOOD_LOSS_RATE) * 15.0;
    } else {
        score -= (GOOD_LOSS_RATE - EXCELLENT_LOSS_RATE) * 10.0;
        score -= (ACCEPTABLE_LOSS_RATE - GOOD_LOSS_RATE) * 15.0;
        score -= (packetLossRate - ACCEPTABLE_LOSS_RATE) * 20.0;
    }

    // Jitter penalty
    if (jitterMs <= EXCELLENT_JITTER) {
        // No penalty for excellent jitter
    } else if (jitterMs <= GOOD_JITTER) {
        score -= (jitterMs - EXCELLENT_JITTER) * 0.5;
    } else if (jitterMs <= ACCEPTABLE_JITTER) {
        score -= (GOOD_JITTER - EXCELLENT_JITTER) * 0.5;
        score -= (jitterMs - GOOD_JITTER) * 1.0;
    } else {
        score -= (GOOD_JITTER - EXCELLENT_JITTER) * 0.5;
        score -= (ACCEPTABLE_JITTER - GOOD_JITTER) * 1.0;
        score -= (jitterMs - ACCEPTABLE_JITTER) * 1.5;
    }

    // RTT penalty
    if (rttMs <= EXCELLENT_RTT) {
        // No penalty for excellent RTT
    } else if (rttMs <= GOOD_RTT) {
        score -= (rttMs - EXCELLENT_RTT) * 0.2;
    } else if (rttMs <= ACCEPTABLE_RTT) {
        score -= (GOOD_RTT - EXCELLENT_RTT) * 0.2;
        score -= (rttMs - GOOD_RTT) * 0.3;
    } else {
        score -= (GOOD_RTT - EXCELLENT_RTT) * 0.2;
        score -= (ACCEPTABLE_RTT - GOOD_RTT) * 0.3;
        score -= (rttMs - ACCEPTABLE_RTT) * 0.5;
    }

    // Incorporate smoothness index (weighted 20%)
    double smoothnessPenalty = (100.0 - smoothnessIndex) * 0.2;
    score -= smoothnessPenalty;

    return std::max(0.0, std::min(100.0, score));
}

} // namespace nccs
