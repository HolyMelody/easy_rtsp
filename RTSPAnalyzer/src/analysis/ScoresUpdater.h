#pragma once

#include <QVector>
#include <QTableWidget>
#include <QLabel>
#include "analysis/RTSPDataModels.h"
#include "analysis/AudioVideoSyncModels.h"
#include "analysis/StandardsComplianceMatrix.h"

namespace nccs {

class RTSPAnalyzerThread;
class ComplianceScorer;
class TransportHealthScorer;
class CodecScorer;

struct AssessmentSnapshot {
    ComplianceScore compliance;
    TransportHealthScore transport;
    CodecScore codec;
    AudioScore audio;
    QVector<ComplianceMatrixRow> matrixRows;
    double overallScore = 0.0;
    QString category = "Critical";
    QString categoryColor = "#D13438";
};

struct ScoresContext {
    RTSPAnalyzerThread* analyzer = nullptr;
    ComplianceScorer* complianceScorer = nullptr;
    TransportHealthScorer* transportScorer = nullptr;
    CodecScorer* codecScorer = nullptr;
    AudioScore* audioScore = nullptr;
    QTableWidget* complianceTable = nullptr;
    QLabel* overallScoreLabel = nullptr;
    QLabel* scoreCategoryLabel = nullptr;
    QLabel* transportScoreLabel = nullptr;
    QLabel* codecScoreLabel = nullptr;
    QLabel* complianceScoreLabel = nullptr;
    QLabel* audioScoreLabel = nullptr;
    const QVector<RTPStats>* qosSamples = nullptr;
    const QVector<NALUInfo>* gopHistory = nullptr;
    const SDPInfo* lastSdpInfo = nullptr;
    const AudioStreamInfo* audioStreamInfo = nullptr;
    const AudioVideoSyncMetrics* audioSyncMetrics = nullptr;
};

AssessmentSnapshot buildAssessmentSnapshot(const ScoresContext& ctx);
void applyAssessmentSnapshot(const ScoresContext& ctx, const AssessmentSnapshot& snapshot);
void updateScores(const ScoresContext& ctx);

} // namespace nccs
