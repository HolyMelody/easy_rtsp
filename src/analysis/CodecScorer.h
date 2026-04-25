#pragma once

#include "RTSPDataModels.h"
#include <QVector>
#include <cmath>
#include <algorithm>

namespace nccs {

class CodecScorer {
public:
    CodecScorer() = default;

    CodecScore calculateScore(const QVector<NALUInfo>& naluHistory, const GOPMetrics& gopMetrics, const SDPInfo& sdpInfo = {}) {
        CodecScore score;
        if (naluHistory.isEmpty() && sdpInfo.mediaStreams.isEmpty()) return score;

        // Check SDP for parameters first
        checkSdpParameters(sdpInfo, score);

        // 1. GOP Stability (40% weight)
        score.gopStability = gopMetrics.gopStability;
        score.avgGopSize = gopMetrics.avgGopLengthMs;

        // 2. I/P Size Ratio (30% weight)
        calculateIPRatio(naluHistory, score);

        // 3. NALU Compliance (SPS/PPS check) (20% weight)
        checkCompliance(naluHistory, score);

        // 4. Timing Smoothness (10% weight)
        score.timingSmoothness = gopMetrics.timingScore;

        // Overall calculation
        score.overallScore = (score.gopStability * 0.4) + 
                             (score.iFrameRatioScore * 0.3) + 
                             (score.naluCompliance * 0.2) + 
                             (score.timingSmoothness * 0.1);

        return score;
    }

private:
    void checkSdpParameters(const SDPInfo& sdpInfo, CodecScore& score) {
        for (const auto& media : sdpInfo.mediaStreams) {
            if (media.mediaType == "video") {
                if (!media.spropParameterSets.isEmpty() || !media.profileLevelId.isEmpty()) {
                    score.hasSdpParameters = true;
                    break;
                }
            }
        }
    }

    void calculateIPRatio(const QVector<NALUInfo>& naluHistory, CodecScore& score) {
        long long iTotal = 0;
        int iCount = 0;
        long long pTotal = 0;
        int pCount = 0;

        for (const auto& nalu : naluHistory) {
            if (nalu.type == NALUType::IDR) {
                iTotal += nalu.size;
                iCount++;
            } else if (nalu.type == NALUType::Slice || nalu.type == NALUType::P_Slice || nalu.type == NALUType::B_Slice) {
                pTotal += nalu.size;
                pCount++;
            }
        }

        if (iCount > 0 && pCount > 0) {
            double avgI = (double)iTotal / iCount;
            double avgP = (double)pTotal / pCount;
            score.iToPRatio = avgI / avgP;

            // Ideal ratio is between 5 and 20.
            if (score.iToPRatio >= 5.0 && score.iToPRatio <= 20.0) {
                score.iFrameRatioScore = 100.0;
            } else if (score.iToPRatio < 1.0 || score.iToPRatio > 50.0) {
                score.iFrameRatioScore = 40.0; // Significant penalty
            } else {
                score.iFrameRatioScore = 80.0;
            }
        } else if (iCount == 0 && pCount > 0) {
            // Only P frames seen so far
            score.iToPRatio = 0.0;
            score.iFrameRatioScore = 50.0; // Penalty for no I-frames in history
        } else {
            score.iFrameRatioScore = 100.0; // Default if not enough data
        }
    }

    void checkCompliance(const QVector<NALUInfo>& naluHistory, CodecScore& score) {
        bool hasInBandSps = false;
        bool hasInBandPps = false;
        
        for (const auto& nalu : naluHistory) {
            if (nalu.type == NALUType::SPS) hasInBandSps = true;
            if (nalu.type == NALUType::PPS) hasInBandPps = true;
        }

        // Determine transmission mode
        if (hasInBandSps || hasInBandPps) {
            if (score.hasSdpParameters) {
                score.transmissionMode = ParameterSetMode::Hybrid;
            } else {
                score.transmissionMode = ParameterSetMode::InBand;
            }
            score.naluCompliance = 100.0;
            score.missingSpsPpsCount = 0;
        } else if (score.hasSdpParameters) {
            score.transmissionMode = ParameterSetMode::OutOfBand;
            // In OutOfBand mode, we don't penalize for missing in-band SPS/PPS
            score.naluCompliance = 100.0; 
            score.missingSpsPpsCount = 0;
        } else {
            score.transmissionMode = ParameterSetMode::Unknown;
            score.naluCompliance = 0.0;
            score.missingSpsPpsCount = 2;
        }
    }
};

} // namespace nccs
