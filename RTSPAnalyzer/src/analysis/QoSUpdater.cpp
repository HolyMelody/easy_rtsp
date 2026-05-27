#include "QoSUpdater.h"

#include <QDateTime>

#include "qcustomplot.h"
#include "ui/qt/JitterWaterLevelWidget.h"

namespace nccs {

void updateQoSDisplay(const RTPStats& stats, const QoSWidgets& widgets)
{
    static qint64 startTimeMs = QDateTime::currentMSecsSinceEpoch();
    const double timeSec = (QDateTime::currentMSecsSinceEpoch() - startTimeMs) / 1000.0;

    double lossRate = 0.0;
    if (widgets.useBackendTruth && widgets.lossValLabel) {
        bool ok = false;
        const double backendLoss = widgets.lossValLabel->text().toDouble(&ok);
        lossRate = ok ? backendLoss : 0.0;
    } else if (stats.totalPackets + stats.lostPackets > 0) {
        lossRate = stats.lostPackets * 100.0 / (stats.totalPackets + stats.lostPackets);
    }

    if (widgets.statusLabel) {
        widgets.statusLabel->setText(QString("Loss: %1%% | Bitrate: %2 kbps | Jitter: %3 ms")
            .arg(QString::number(lossRate, 'f', 2))
            .arg(QString::number(stats.bitrateKbps, 'f', 1))
            .arg(QString::number(stats.jitterMs, 'f', 1)));
    }

    const double windowStart = timeSec - 60.0;

    if (widgets.lossGraph && widgets.lossChart) {
        widgets.lossGraph->addData(timeSec, lossRate);
        widgets.lossGraph->data()->removeBefore(windowStart);
        widgets.lossChart->xAxis->setRange(timeSec, 60, Qt::AlignRight);
        widgets.lossChart->yAxis->rescale();
        if (widgets.lossChart->yAxis->range().upper < 5.0) {
            widgets.lossChart->yAxis->setRangeUpper(5.0);
        }
        widgets.lossChart->replot(QCustomPlot::rpQueuedReplot);
    }

    if (widgets.bitrateGraph && widgets.bitrateChart) {
        widgets.bitrateGraph->addData(timeSec, stats.bitrateKbps);
        widgets.bitrateGraph->data()->removeBefore(windowStart);
        widgets.bitrateChart->xAxis->setRange(timeSec, 60, Qt::AlignRight);
        widgets.bitrateChart->yAxis->rescale();
        if (widgets.bitrateChart->yAxis->range().upper < 1000.0) {
            widgets.bitrateChart->yAxis->setRangeUpper(2000.0);
        }
        widgets.bitrateChart->replot(QCustomPlot::rpQueuedReplot);
    }

    if (widgets.jitterGraph && widgets.jitterChart) {
        widgets.jitterGraph->addData(timeSec, stats.jitterMs);
        widgets.jitterGraph->data()->removeBefore(windowStart);
        widgets.jitterChart->xAxis->setRange(timeSec, 60, Qt::AlignRight);
        widgets.jitterChart->yAxis->rescale();
        if (widgets.jitterChart->yAxis->range().upper < 10.0) {
            widgets.jitterChart->yAxis->setRangeUpper(20.0);
        }
        widgets.jitterChart->replot(QCustomPlot::rpQueuedReplot);
    }

    if (widgets.jitterWidget) {
        widgets.jitterWidget->updateLevel(stats.jitterMs);
    }
}

} // namespace nccs
