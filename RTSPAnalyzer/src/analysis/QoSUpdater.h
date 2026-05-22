#pragma once

#include "analysis/RTSPDataModels.h"
#include <QLabel>

class QCustomPlot;
class QCPGraph;
class QWidget;

namespace nccs {
class JitterWaterLevelWidget;
class VideoRenderWidget;

struct QoSWidgets {
    QCustomPlot* lossChart = nullptr;
    QCPGraph* lossGraph = nullptr;
    QCustomPlot* bitrateChart = nullptr;
    QCPGraph* bitrateGraph = nullptr;
    QCustomPlot* jitterChart = nullptr;
    QCPGraph* jitterGraph = nullptr;
    JitterWaterLevelWidget* jitterWidget = nullptr;
    VideoRenderWidget* videoWidget = nullptr;
    QLabel* statusLabel = nullptr;
    QLabel* lossValLabel = nullptr;
    bool useBackendTruth = false;
};

void updateQoSDisplay(const RTPStats& stats, const QoSWidgets& widgets);

} // namespace nccs
