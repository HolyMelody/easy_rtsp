#pragma once

#include <QVector>
#include "analysis/RTSPDataModels.h"

namespace nccs {
class GopBarWidget;

void updateGopBar(GopBarWidget* widget,
                  const QVector<NALUInfo>& history,
                  const QVector<GopSummaryItem>& gops);

} // namespace nccs
