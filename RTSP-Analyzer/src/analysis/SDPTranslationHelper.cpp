#include "SDPTranslationHelper.h"
#include "analysis/SDPTranslator.h"

#include <QDebug>
#include <QString>

namespace nccs {

void updateSDPTranslationWidget(QTextEdit* textWidget, const SDPInfo& sdpInfo)
{
    if (!textWidget) {
        return;
    }

    SDPTranslator translator;
    QString translation = translator.translate(sdpInfo);

    if (!sdpInfo.rawLines.isEmpty()) {
        const int maxRawLines = 24;
        const int shownLines = qMin(maxRawLines, sdpInfo.rawLines.size());
        translation += QString("\n\n=== Raw SDP Excerpt (%1/%2) ===\n")
            .arg(shownLines)
            .arg(sdpInfo.rawLines.size());
        for (int i = 0; i < shownLines; ++i) {
            translation += sdpInfo.rawLines.at(i) + "\n";
        }
        if (sdpInfo.rawLines.size() > shownLines) {
            translation += QString("... (%1 more lines omitted)\n")
                .arg(sdpInfo.rawLines.size() - shownLines);
        }
    }

    textWidget->setText(translation);
    qDebug() << "[SDPTranslationHelper] set text length:" << translation.length();
    textWidget->update();
}

} // namespace nccs
