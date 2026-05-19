#include "GopUpdater.h"
#include "ui/qt/RTSPAnalysisPage.h"

namespace nccs {

void updateGopBar(GopBarWidget* widget,
                  const QVector<NALUInfo>& history,
                  const QVector<GopSummaryItem>& gops)
{
    if (!widget) return;
    widget->updateData(history, gops);
}

} // namespace nccs
