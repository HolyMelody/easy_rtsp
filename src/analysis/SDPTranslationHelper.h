#pragma once

#include <QTextEdit>
#include "analysis/RTSPDataModels.h"

namespace nccs {

void updateSDPTranslationWidget(QTextEdit* textWidget, const SDPInfo& sdpInfo);

} // namespace nccs
