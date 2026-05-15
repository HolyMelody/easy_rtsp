#include "SDPTranslationHelper.h"
#include "analysis/SDPTranslator.h"
#include <QString>
#include <QDebug>

namespace nccs {

void updateSDPTranslationWidget(QTextEdit* textWidget, const SDPInfo& sdpInfo)
{
    if (!textWidget) return;

    SDPTranslator translator;
    QString translation = translator.translate(sdpInfo);

    if (!sdpInfo.rawLines.isEmpty()) {
        translation += "\n\n=== 原始 SDP ===\n";
        translation += sdpInfo.rawLines.join("\n");
    }

    textWidget->setText(translation);
    qDebug() << "[SDPTranslationHelper] set text length:" << translation.length();
    textWidget->update();
}

} // namespace nccs
