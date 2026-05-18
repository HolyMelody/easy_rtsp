#include "TSharkCommandBuilder.h"

namespace nccs {

QStringList TSharkCommandBuilder::offlineAnalysisArgs(const QString& filePath, const QString& filter)
{
    QStringList args;
    args << "-r" << filePath;
    if (!filter.isEmpty()) {
        args << "-Y" << filter;
    }
    args << "-T" << "json"
         << "-e" << "frame.number"
         << "-e" << "frame.time_relative"
         << "-e" << "frame.protocols"
         << "-e" << "ip.src"
         << "-e" << "ip.dst"
         << "-e" << "_ws.col.Info";
    return args;
}

QStringList TSharkCommandBuilder::liveCaptureArgs(const QString& interfaceName, const QString& filter, int bufferSizeMb)
{
    QStringList args;
    QString iface = interfaceName.trimmed();
    if (iface.isEmpty()) {
        return QStringList();
    }

    args << "-i" << iface;
    if (bufferSizeMb > 0) {
        args << "-B" << QString::number(bufferSizeMb);
    }
    if (!filter.isEmpty()) {
        args << "-f" << filter;
    }

    args << "-l" << "-T" << "ek" << "-x";
    args << "-o" << "rtp.heuristic_rtp:TRUE";
    args << "-d" << "tcp.port==554,rtsp"
         << "-d" << "tcp.port==8554,rtsp"
         << "-d" << "udp.port==1000-65535,rtp";
    return args;
}

QStringList TSharkCommandBuilder::packetDetailArgs(const QString& pcapPath, int frameNumber)
{
    QStringList args;
    args << "-r" << pcapPath
         << "-Y" << QString("frame.number == %1").arg(frameNumber)
         << "-T" << "json" << "-V";
    return args;
}

} // namespace nccs
