#pragma once

#include <QString>
#include <QStringList>

namespace nccs {

class TSharkCommandBuilder {
public:
    static QStringList offlineAnalysisArgs(const QString& filePath, const QString& filter);
    static QStringList liveCaptureArgs(const QString& interfaceName, const QString& filter, int bufferSizeMb);
    static QStringList packetDetailArgs(const QString& pcapPath, int frameNumber);
};

} // namespace nccs
