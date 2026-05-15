#include "GopUpdater.h"
#include "ui/qt/RTSPAnalysisPage.h"

namespace nccs {

void updateGopBar(GopBarWidget* widget, const QVector<NALUInfo>& history)
{
    if (!widget) return;
    widget->updateData(history);
}

} // namespace nccs
