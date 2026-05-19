#include "SDPTranslationHelper.h"
#include "analysis/SDPTranslator.h"

#include <QDebug>
#include <QTextEdit>
#include <QStringList>
#include <QString>

namespace nccs {

void updateSDPTranslationWidget(QTextEdit* textWidget, const SDPInfo& sdpInfo)
{
    if (!textWidget) {
        return;
    }

    SDPTranslator translator;
    QString translation = translator.translate(sdpInfo);

    QStringList semanticHeader;
    semanticHeader << QString("SDP streams: %1").arg(sdpInfo.mediaStreams.size());
    semanticHeader << QString("warnings: %1").arg(sdpInfo.warnings.size());
    if (!sdpInfo.sessionName.isEmpty()) {
        semanticHeader << QString("session: %1").arg(sdpInfo.sessionName);
    }
    if (!sdpInfo.connectionAddr.isEmpty()) {
        semanticHeader << QString("connection: %1").arg(sdpInfo.connectionAddr);
    }
    translation.prepend(QString("=== Semantic SDP Summary ===\n%1\n\n")
        .arg(semanticHeader.join(" | ")));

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
