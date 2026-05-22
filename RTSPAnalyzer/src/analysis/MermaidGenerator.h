#pragma once

#include <QString>
#include <QVector>
#include "analysis/RTSPDataModels.h"

namespace nccs {

QString generateMermaidScript(const QVector<SignalingRecord>& records);

} // namespace nccs
