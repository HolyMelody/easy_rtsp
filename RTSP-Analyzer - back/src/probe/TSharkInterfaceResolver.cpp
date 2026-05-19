#include "TSharkInterfaceResolver.h"

#include <QDebug>
#include <QHostAddress>
#include <QNetworkAddressEntry>
#include <QNetworkInterface>
#include <QProcess>

namespace nccs {

void TSharkInterfaceResolver::setTSharkPath(const QString& path)
{
    m_tsharkPath = path;
}

void TSharkInterfaceResolver::cacheInterfaceList()
{
    m_ifaceMacToIndex.clear();
    m_interfaceList.clear();
    if (m_tsharkPath.isEmpty()) return;

    QProcess listProc;
    listProc.start(m_tsharkPath, QStringList{"-D"});
    if (!listProc.waitForStarted() || !listProc.waitForFinished(5000)) {
        qDebug() << "[TShark] cacheInterfaceList: tshark -D failed";
        return;
    }

    const QByteArray rawOutput = listProc.readAllStandardOutput();
    QString output = QString::fromLocal8Bit(rawOutput);
    if (output.contains("\uFFFD")) {
        output = QString::fromUtf8(rawOutput);
    }

    for (const QString& line : output.split('\n')) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;

        m_interfaceList.append(trimmed);

        const int dotPos = trimmed.indexOf('.');
        if (dotPos <= 0) continue;
        const QString index = trimmed.left(dotPos).trimmed();

        const int npfStart = dotPos + 2;
        const int parenPos = trimmed.indexOf(" (", npfStart);
        const QString npfName = (parenPos > npfStart) ? trimmed.mid(npfStart, parenPos - npfStart) : trimmed.mid(npfStart);

        const int guidStart = npfName.indexOf('{');
        const int guidEnd = npfName.indexOf('}', guidStart);
        if (guidStart >= 0 && guidEnd > guidStart) {
            const QString guid = npfName.mid(guidStart, guidEnd - guidStart + 1).toLower();
            m_ifaceMacToIndex[guid] = index;
            qDebug() << "[TShark] cacheInterfaceList: GUID" << guid << "-> index" << index;
        }
    }

    qDebug() << "[TShark] cacheInterfaceList: cached" << m_ifaceMacToIndex.size() << "interfaces";
}

QString TSharkInterfaceResolver::detectInterfaceForHost(const QString& hostIp)
{
    const QHostAddress targetAddr(hostIp);
    if (targetAddr.isNull()) {
        qDebug() << "[TShark] detectInterfaceForHost: invalid IP" << hostIp;
        return QString();
    }

    cacheInterfaceList();

    for (const QNetworkInterface& iface : QNetworkInterface::allInterfaces()) {
        if (iface.flags() & QNetworkInterface::IsLoopBack) continue;
        if (!(iface.flags() & QNetworkInterface::IsUp)) continue;

        for (const QNetworkAddressEntry& entry : iface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol) continue;

            const quint32 local = entry.ip().toIPv4Address();
            const quint32 target = targetAddr.toIPv4Address();
            const quint32 mask = entry.netmask().toIPv4Address();

            if ((local & mask) == (target & mask)) {
                const QString mac = iface.hardwareAddress().toLower().remove(':').remove('-');
                const QString rawName = iface.name().toLower();

                qDebug() << "[TShark] Subnet match:" << hostIp << "<->" << entry.ip().toString()
                         << "on" << iface.humanReadableName() << "mac:" << mac << "rawName:" << rawName;

                if (m_ifaceMacToIndex.contains(rawName)) {
                    const QString idx = m_ifaceMacToIndex[rawName];
                    qDebug() << "[TShark] Matched by rawName -> index" << idx;
                    return idx;
                }

                QProcess listProc;
                listProc.start(m_tsharkPath, QStringList{"-D"});
                if (listProc.waitForStarted() && listProc.waitForFinished(5000)) {
                    const QString output = QString::fromLocal8Bit(listProc.readAllStandardOutput());
                    const QString humanName = iface.humanReadableName();
                    for (const QString& line : output.split('\n')) {
                        const bool matchesWifi =
                            humanName.contains("WLAN", Qt::CaseInsensitive) ||
                            humanName.contains("Wi-Fi", Qt::CaseInsensitive) ||
                            humanName.contains("Wireless", Qt::CaseInsensitive);

                        if (line.contains(humanName, Qt::CaseInsensitive) ||
                            (humanName.contains("Ethernet", Qt::CaseInsensitive) && line.contains("Ethernet", Qt::CaseInsensitive)) ||
                            (matchesWifi && (line.contains("WLAN", Qt::CaseInsensitive) || line.contains("Wi-Fi", Qt::CaseInsensitive) || line.contains("Wireless", Qt::CaseInsensitive)))) {
                            const int dotPos = line.trimmed().indexOf('.');
                            if (dotPos > 0) {
                                const QString idx = line.trimmed().left(dotPos).trimmed();
                                qDebug() << "[TShark] Matched by description match (" << humanName << ") -> index" << idx;
                                return idx;
                            }
                        }
                    }
                }

                const QString fallbackName = iface.name().trimmed();
                if (!fallbackName.isEmpty()) {
                    qWarning() << "[TShark] detectInterfaceForHost: tshark -D did not produce a stable match for"
                               << iface.humanReadableName()
                               << "- falling back to local interface name" << fallbackName;
                    return fallbackName;
                }

                qDebug() << "[TShark] detectInterfaceForHost: no tshark interface match for" << iface.humanReadableName();
                return QString();
            }
        }
    }

    qDebug() << "[TShark] detectInterfaceForHost: no interface found for" << hostIp;
    return QString();
}

} // namespace nccs
