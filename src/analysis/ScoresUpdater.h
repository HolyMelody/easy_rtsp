#pragma once

#include <QVector>
#include <QTableWidget>
#include <QLabel>
#include "analysis/RTSPDataModels.h"

namespace nccs {

class RTSPAnalyzerThread;
class ComplianceScorer;
class TransportHealthScorer;
class CodecScorer;

struct ScoresContext {
    RTSPAnalyzerThread* analyzer = nullptr;
    ComplianceScorer* complianceScorer = nullptr;
    TransportHealthScorer* transportScorer = nullptr;
    CodecScorer* codecScorer = nullptr;
    QTableWidget* complianceTable = nullptr;
    QLabel* overallScoreLabel = nullptr;
    QLabel* scoreCategoryLabel = nullptr;
    QLabel* transportScoreLabel = nullptr;
    QLabel* codecScoreLabel = nullptr;
    QLabel* complianceScoreLabel = nullptr;
    QVector<RTPStats>* qosSamples = nullptr;
    QVector<NALUInfo>* gopHistory = nullptr;
    SDPInfo* lastSdpInfo = nullptr;
};

void updateScores(const ScoresContext& ctx);

} // namespace nccs
