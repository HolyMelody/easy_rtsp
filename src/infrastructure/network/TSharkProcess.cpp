#include "TSharkProcess.h"
#include <QDebug>
#include <QFileInfo>
#include <QNetworkAddressEntry>

namespace nccs {

TSharkProcess::TSharkProcess(QObject* parent)
    : QObject(parent)
    , m_tsharkPath("tshark") // Default to PATH
    , m_process(new QProcess(this))
{
    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &TSharkProcess::onProcessFinished);
    connect(m_process, &QProcess::readyReadStandardOutput,
            this, &TSharkProcess::onReadyReadStandardOutput);
    connect(m_process, &QProcess::readyReadStandardError,
            this, &TSharkProcess::onReadyReadStandardError);
}

void TSharkProcess::setTSharkPath(const QString& path)
{
    m_tsharkPath = path;
}

bool TSharkProcess::analyzePcap(const QString& filePath, const QString& filter)
{
    if (!QFileInfo::exists(filePath)) {
        emit errorOccurred("Pcap file does not exist: " + filePath);
        return false;
    }

    stopCapture();
    m_isLiveCapture = false;
    m_outputBuffer.clear();

    QStringList arguments;
    arguments << "-r" << filePath;
    if (!filter.isEmpty()) {
        arguments << "-Y" << filter;
    }
    arguments << "-T" << "json";
    // Limit fields to improve performance
    arguments << "-e" << "frame.number"
              << "-e" << "frame.time_relative"
              << "-e" << "frame.protocols"
              << "-e" << "ip.src"
              << "-e" << "ip.dst"
              << "-e" << "_ws.col.Info";

    qDebug() << "[TShark] Starting offline analysis:" << arguments.join(" ");
    m_process->start(m_tsharkPath, arguments);
    
    if (!m_process->waitForStarted()) {
        emit errorOccurred("Failed to start TShark process at: " + m_tsharkPath);
        return false;
    }

    return true;
}

void TSharkProcess::cacheInterfaceList()
{
    m_ifaceMacToIndex.clear();
    if (m_tsharkPath.isEmpty()) return;

    QProcess listProc;
    listProc.start(m_tsharkPath, QStringList{"-D"});
    if (!listProc.waitForStarted() || !listProc.waitForFinished(5000)) {
        qDebug() << "[TShark] cacheInterfaceList: tshark -D failed";
        return;
    }

    QString output = QString::fromLocal8Bit(listProc.readAllStandardOutput());
    int lineNum = 0;
    for (const QString& line : output.split('\n')) {
        lineNum++;
        QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;

        // Format: "5. \Device\NPF_{D8B484FE-...} (WLAN)"
        // Extract index (number before dot)
        int dotPos = trimmed.indexOf('.');
        if (dotPos <= 0) continue;
        QString index = trimmed.left(dotPos).trimmed();

        // Extract NPF device name: between dot+2 and " ("
        int npfStart = dotPos + 2;
        int parenPos = trimmed.indexOf(" (", npfStart);
        QString npfName = (parenPos > npfStart) ? trimmed.mid(npfStart, parenPos - npfStart) : trimmed.mid(npfStart);

        // Extract GUID from NPF name: \Device\NPF_{GUID}
        int guidStart = npfName.indexOf('{');
        int guidEnd   = npfName.indexOf('}', guidStart);
        if (guidStart >= 0 && guidEnd > guidStart) {
            QString guid = npfName.mid(guidStart, guidEnd - guidStart + 1).toLower();
            m_ifaceMacToIndex[guid] = index;
            qDebug() << "[TShark] cacheInterfaceList: GUID" << guid << "-> index" << index;
        }
    }
    qDebug() << "[TShark] cacheInterfaceList: cached" << m_ifaceMacToIndex.size() << "interfaces";
}

QString TSharkProcess::detectInterfaceForHost(const QString& hostIp)
{
    QHostAddress targetAddr(hostIp);
    if (targetAddr.isNull()) {
        qDebug() << "[TShark] detectInterfaceForHost: invalid IP" << hostIp;
        return QString();
    }

    // Step 1: Find which local interface is on the same subnet as hostIp
    for (const QNetworkInterface& iface : QNetworkInterface::allInterfaces()) {
        if (iface.flags() & QNetworkInterface::IsLoopBack) continue;
        if (!(iface.flags() & QNetworkInterface::IsUp)) continue;

        for (const QNetworkAddressEntry& entry : iface.addressEntries()) {
            if (entry.ip().protocol() != QAbstractSocket::IPv4Protocol) continue;

            quint32 local  = entry.ip().toIPv4Address();
            quint32 target = targetAddr.toIPv4Address();
            quint32 mask   = entry.netmask().toIPv4Address();

            if ((local & mask) == (target & mask)) {
                // Same subnet → try to match by MAC address against cached tshark -D list
                QString mac = iface.hardwareAddress().toLower().remove(':').remove('-');
                // Also try the raw name as GUID
                QString rawName = iface.name().toLower();

                // Try MAC match first
                for (auto it = m_ifaceMacToIndex.constBegin(); it != m_ifaceMacToIndex.constEnd(); ++it) {
                    // The GUID in tshark -D output doesn't directly match MAC or name
                    // So we need a different approach: match by description
                    Q_UNUSED(it);
                }

                // Fallback: match by human-readable name in tshark -D output
                // Since we have the cached list with GUIDs, and QNetworkInterface doesn't expose GUID,
                // let's just iterate tshark -D output and match by description
                qDebug() << "[TShark] Subnet match:" << hostIp << "<->" << entry.ip().toString()
                         << "on" << iface.humanReadableName() << "mac:" << mac << "rawName:" << rawName;

                // Try matching by rawName in GUID map
                if (m_ifaceMacToIndex.contains(rawName)) {
                    QString idx = m_ifaceMacToIndex[rawName];
                    qDebug() << "[TShark] Matched by rawName -> index" << idx;
                    return idx;
                }

                // Last resort: match by human-readable name
                // Re-run tshark -D inline to find description match
                QProcess listProc;
                listProc.start(m_tsharkPath, QStringList{"-D"});
                if (listProc.waitForStarted() && listProc.waitForFinished(5000)) {
                    QString output = QString::fromLocal8Bit(listProc.readAllStandardOutput());
                    QString humanName = iface.humanReadableName();
                    for (const QString& line : output.split('\n')) {
                        if (line.contains(humanName)) {
                            int dotPos = line.trimmed().indexOf('.');
                            if (dotPos > 0) {
                                QString idx = line.trimmed().left(dotPos).trimmed();
                                qDebug() << "[TShark] Matched by description -> index" << idx;
                                return idx;
                            }
                        }
                    }
                }

                qDebug() << "[TShark] detectInterfaceForHost: no tshark interface match for" << iface.humanReadableName();
                return QString();
            }
        }
    }

    qDebug() << "[TShark] detectInterfaceForHost: no interface found for" << hostIp;
    return QString();
}

bool TSharkProcess::startLiveCapture(const QString& interface, const QString& filter)
{
    stopCapture();
    m_isLiveCapture = true;
    m_outputBuffer.clear();
    m_liveLineBuffer.clear();

    QStringList arguments;
    QString iface = interface.trimmed();
    if (iface.isEmpty()) {
        // Fallback: interface index "1" (may be wrong, but better than nothing)
        iface = "1";
    }
    arguments << "-i" << iface;
    if (!filter.isEmpty()) {
        arguments << "-f" << filter; // Capture filter (BPF)
    }
    
    // For live JSON, we use -l (line-buffered) and EK format for performance
    arguments << "-l" << "-T" << "ek"; 
    arguments << "-e" << "frame.number"
              << "-e" << "frame.time_relative"
              << "-e" << "frame.protocols"
              << "-e" << "ip.src"
              << "-e" << "ip.dst"
              << "-e" << "_ws.col.Info";

    qDebug() << "[TShark] Starting live capture:" << arguments.join(" ");
    m_process->start(m_tsharkPath, arguments);
    if (!m_process->waitForStarted()) {
        emit errorOccurred("Failed to start live TShark capture at: " + m_tsharkPath);
        return false;
    }
    return true;
}

void TSharkProcess::stopCapture()
{
    if (m_process->state() != QProcess::NotRunning) {
        m_process->terminate();
        if (!m_process->waitForFinished(3000)) {
            m_process->kill();
        }
    }
}

bool TSharkProcess::isRunning() const
{
    return m_process->state() != QProcess::NotRunning;
}

void TSharkProcess::onReadyReadStandardOutput()
{
    if (m_isLiveCapture) {
        QByteArray newData = m_process->readAllStandardOutput();
        qDebug() << "[TShark] stdout received" << newData.size() << "bytes";
        m_liveLineBuffer.append(newData);

        int newlineIndex = -1;
        while ((newlineIndex = m_liveLineBuffer.indexOf('\n')) >= 0) {
            QByteArray line = m_liveLineBuffer.left(newlineIndex);
            m_liveLineBuffer.remove(0, newlineIndex + 1);

            line = line.trimmed();
            if (line.isEmpty() || line.startsWith("{\"index\"")) {
                continue;
            }

            QJsonParseError parseError{};
            QJsonDocument doc = QJsonDocument::fromJson(line, &parseError);
            if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
                qDebug() << "[TShark] JSON parse error:" << parseError.errorString()
                         << "line:" << line.left(120);
                continue;
            }

            TSharkPacket pkt = parseSingleJsonObj(doc.object());
            qDebug() << "[TShark] Parsed packet frame#" << pkt.frameNumber
                     << "proto:" << pkt.protocol << "src:" << pkt.source;
            if (pkt.frameNumber > 0) {
                emit packetReceived(pkt);
            }
        }
    } else {
        m_outputBuffer.append(m_process->readAllStandardOutput());
    }
}

void TSharkProcess::onReadyReadStandardError()
{
    QByteArray err = m_process->readAllStandardError();
    if (!err.isEmpty()) {
        qDebug() << "[TShark Error/Warning]" << err;
    }
}

void TSharkProcess::onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_isLiveCapture) {
        if (exitStatus == QProcess::CrashExit) {
            emit errorOccurred("TShark live capture crashed");
            return;
        }

        if (exitCode != 0) {
            QString error = m_process->readAllStandardError();
            if (error.trimmed().isEmpty()) {
                error = "TShark live capture exited with code " + QString::number(exitCode);
            } else {
                error = "TShark live capture exited with code " + QString::number(exitCode) + ": " + error;
            }
            emit errorOccurred(error);
            return;
        }

        qDebug() << "[TShark] Live capture finished";
        return;
    }

    if (exitStatus == QProcess::CrashExit) {
        emit errorOccurred("TShark process crashed");
        return;
    }

    if (exitCode != 0) {
        QString error = m_process->readAllStandardError();
        emit errorOccurred("TShark exited with code " + QString::number(exitCode) + ": " + error);
        return;
    }

    QVector<TSharkPacket> packets = parseJsonArray(m_outputBuffer);
    emit analysisFinished(packets);
}

TSharkPacket TSharkProcess::parseSingleJsonObj(const QJsonObject& obj)
{
    TSharkPacket pkt;
    pkt.frameNumber = -1;

    QJsonObject layers = obj;
    if (obj.contains("layers")) {
        layers = obj.value("layers").toObject();
    }

    auto getFirst = [](const QJsonValue& val) -> QString {
        if (val.isArray()) return val.toArray().first().toString();
        return val.toString();
    };

    pkt.frameNumber = getFirst(layers.value("frame_number")).toInt();
    pkt.relativeTime = getFirst(layers.value("frame_time_relative")).toDouble();
    pkt.protocol = getFirst(layers.value("frame_protocols"));
    pkt.source = getFirst(layers.value("ip_src"));
    pkt.destination = getFirst(layers.value("ip_dst"));
    pkt.info = getFirst(layers.value("_ws_col_Info"));
    pkt.rawDetails = layers;

    return pkt;
}

QVector<TSharkPacket> TSharkProcess::parseJsonArray(const QByteArray& data)
{
    QVector<TSharkPacket> result;
    QJsonDocument doc = QJsonDocument::fromJson(data);
    if (doc.isNull() || !doc.isArray()) {
        qWarning() << "[TShark] Failed to parse JSON or not an array";
        return result;
    }

    QJsonArray arr = doc.array();
    for (const QJsonValue& val : arr) {
        QJsonObject obj = val.toObject();
        QJsonObject source = obj.value("_source").toObject();
        QJsonObject layers = source.value("layers").toObject();

        auto getFirst = [](const QJsonValue& val) -> QString {
            if (val.isArray()) return val.toArray().first().toString();
            return val.toString();
        };

        TSharkPacket pkt;
        pkt.frameNumber = getFirst(layers.value("frame.number")).toInt();
        pkt.relativeTime = getFirst(layers.value("frame.time_relative")).toDouble();
        pkt.protocol = getFirst(layers.value("frame.protocols"));
        pkt.source = getFirst(layers.value("ip.src"));
        pkt.destination = getFirst(layers.value("ip.dst"));
        pkt.info = getFirst(layers.value("_ws.col.Info"));
        pkt.rawDetails = layers;
        result.append(pkt);
    }

    return result;
}

} // namespace nccs
