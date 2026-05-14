#include "TSharkProcess.h"
#include "TSharkParserWorker.h"
#include <QDebug>
#include <QFileInfo>
#include <QNetworkAddressEntry>
#include <QCoreApplication>
#include <QVariant>
#include <QStandardPaths>

namespace nccs {

TSharkProcess::TSharkProcess(QObject* parent)
    : QObject(parent)
    , m_tsharkPath("tshark") // Default to PATH
    , m_process(new QProcess(this))
    , m_worker(new TSharkParserWorker())
    , m_workerThread(new QThread(this))
{
    // If tshark is not in PATH, try the common Wireshark install location.
    if (QStandardPaths::findExecutable(m_tsharkPath).isEmpty()) {
        const QString wiresharkTshark = QStringLiteral("C:/Program Files/Wireshark/tshark.exe");
        const QString wiresharkTsharkX86 = QStringLiteral("C:/Program Files (x86)/Wireshark/tshark.exe");
        if (QFileInfo::exists(wiresharkTshark)) {
            m_tsharkPath = wiresharkTshark;
        } else if (QFileInfo::exists(wiresharkTsharkX86)) {
            m_tsharkPath = wiresharkTsharkX86;
        }
    }

    // Initialize worker thread
    m_worker->moveToThread(m_workerThread);
    
    connect(m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(this, &TSharkProcess::dataReceivedForWorker, m_worker, &TSharkParserWorker::processData);
    connect(this, &TSharkProcess::resetWorker, m_worker, &TSharkParserWorker::reset);
    
    // Connect worker's parsed packet signal
    connect(m_worker, &TSharkParserWorker::packetParsed, this, [this](const TSharkPacket& pkt) {
        // Keep batching enabled by default to avoid flooding the main thread.
        bool batchEnabled = qApp->property("expert.batch.enabled").isValid() ?
                           qApp->property("expert.batch.enabled").toBool() : true;
                           
        if (batchEnabled) {
            QMutexLocker locker(&m_pendingMutex);
            m_pendingPackets.append(pkt);
            if (m_pendingPackets.size() > m_maxPendingPackets) {
                m_pendingPackets.removeFirst();
                ++m_dropCount;
            }
        } else {
            emit packetReceived(pkt);
        }
    });

    m_workerThread->start();

    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &TSharkProcess::onProcessFinished);
    connect(m_process, &QProcess::readyReadStandardOutput,
            this, &TSharkProcess::onReadyReadStandardOutput);
    connect(m_process, &QProcess::readyReadStandardError,
            this, &TSharkProcess::onReadyReadStandardError);

    // Phase 1 Batching Setup
    int interval = qApp->property("expert.batch.interval_ms").toInt();
    if (interval <= 0) interval = 50; // 榛樿 50ms 鍒锋柊涓€娆★紝骞宠　瀹炴椂鎬у拰 UI 璐熻浇
    m_batchTimer.setInterval(interval);
    m_batchTimer.setTimerType(Qt::CoarseTimer);
    connect(&m_batchTimer, &QTimer::timeout, this, &TSharkProcess::flushPending);

    bool batchEnabled = qApp->property("expert.batch.enabled").isValid() ? 
                       qApp->property("expert.batch.enabled").toBool() : true;
    if (batchEnabled) {
        m_batchTimer.start();
    }
}

void TSharkProcess::setBatchInterval(int ms)
{
    m_batchTimer.setInterval(ms);
}

void TSharkProcess::flushPending()
{
    QVector<TSharkPacket> batch;
    {
        QMutexLocker locker(&m_pendingMutex);
        if (m_userStopped) {
            m_pendingPackets.clear(); // Drop everything if stopped
            return;
        }
        batch.swap(m_pendingPackets);
    }
    if (!batch.isEmpty()) {
        emit packetsReceivedBatch(batch);
    }
    // Periodic performance logging (sampled)
    static int logCounter = 0;
    if (++logCounter % 10 == 0) {
        qDebug() << "[PERF][P1] flush batchSize=" << batch.size()
                 << "drop=" << m_dropCount;
    }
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

void TSharkProcess::setBufferSize(int mb)
{
    m_tsharkBufferSize = mb;
}

void TSharkProcess::setRingBufferSize(int count)
{
    m_maxPendingPackets = count;
}

void TSharkProcess::cacheInterfaceList()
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

    QByteArray rawOutput = listProc.readAllStandardOutput();
    QString output = QString::fromLocal8Bit(rawOutput);
    
    // Fallback: If local8bit results in common broken characters, try UTF-8
    if (output.contains("\uFFFD")) {
        output = QString::fromUtf8(rawOutput);
    }
    
    for (const QString& line : output.split('\n')) {
        QString trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;
        
        m_interfaceList.append(trimmed);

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

    // Ensure interface list is cached before detection
    cacheInterfaceList();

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
                // Same subnet 鈫?try to match by MAC address against cached tshark -D list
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
                    // Some Windows systems use localized adapter names.
                    for (const QString& line : output.split('\n')) {
                        if (line.contains(humanName, Qt::CaseInsensitive) || 
                            (humanName.contains("Ethernet", Qt::CaseInsensitive) && line.contains("Ethernet", Qt::CaseInsensitive)) ||
                            (humanName.contains("WLAN") && (line.contains("WLAN", Qt::CaseInsensitive) || line.contains("Wi-Fi", Qt::CaseInsensitive) || line.contains("鏃犵嚎", Qt::CaseInsensitive))) ||
                            (humanName.contains("鏃犵嚎") && (line.contains("WLAN", Qt::CaseInsensitive) || line.contains("Wi-Fi", Qt::CaseInsensitive)))) {
                            int dotPos = line.trimmed().indexOf('.');
                            if (dotPos > 0) {
                                QString idx = line.trimmed().left(dotPos).trimmed();
                                qDebug() << "[TShark] Matched by description match (" << humanName << ") -> index" << idx;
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

bool TSharkProcess::startLiveCapture(const QString& interfaceName, const QString& filter, const QString& savePath)
{
    m_pendingMutex.lock();
    // m_rtpStates.clear(); // Removed, handled by worker
    m_pendingMutex.unlock();
    
    emit resetWorker();
    
    m_userStopped = false; // Reset flag for new capture
    
    // Ensure process is really stopped before restarting
    if (m_process->state() != QProcess::NotRunning) {
        if (!m_process->waitForFinished(1000)) {
            m_process->kill();
            m_process->waitForFinished(500);
        }
    }
    
    m_isLiveCapture = true;
    m_lastPcapPath = savePath;
    m_outputBuffer.clear();
    m_liveLineBuffer.clear();

    QStringList arguments;
    QString iface = interfaceName.trimmed();
    if (iface.isEmpty()) {
        iface = "1";
    }
    arguments << "-i" << iface;
    if (m_tsharkBufferSize > 0) {
        arguments << "-B" << QString::number(m_tsharkBufferSize);
    }
    if (!filter.isEmpty()) {
        arguments << "-f" << filter;
    }
    
    // Phase 3: Add dual output if savePath is provided
    // Note: TShark cannot easily save to file AND output JSON to stdout in one command 
    // without using pipes which are platform dependent. 
    // We'll use the -w option for the main process if savePath is provided, 
    // but then we lose stdout. 
    // To solve this, we can use TShark's "dumpcap" style for saving and a second process for analysis,
    // OR more simply for this tool, we'll continue using EK output and use -w if we only want pcap.
    // ACTUALLY: We will use a more robust way: use -w and -P (print packets even when writing to file)
    // -V (verbose) or -T (format) with -P
    // IMPORTANT:
    // Use -T ek for live streaming. EK format outputs one JSON object PER LINE.
    // This is the MOST RELIABLE way to parse live tshark data.
    // -x added to include hex raw data for the Hex View.
    arguments << "-l" << "-T" << "ek" << "-x"; 
    
    // Force dissection of RTSP and RTP even on non-standard ports
    // Using -o to enable heuristic RTP and -d for explicit port mapping
    arguments << "-o" << "rtp.heuristic_rtp:TRUE";
    
    // Dynamic 'Decode As' based on common RTSP ports
    arguments << "-d" << "tcp.port==554,rtsp"
              << "-d" << "tcp.port==8554,rtsp";
              
    // Broad UDP port range for RTP discovery
    arguments << "-d" << "udp.port==1000-65535,rtp";

    qDebug() << "[TShark] Starting live capture:" << arguments.join(" ");
    m_process->start(m_tsharkPath, arguments);
    if (!m_process->waitForStarted()) {
        emit errorOccurred("Failed to start live TShark capture at: " + m_tsharkPath);
        return false;
    }
    return true;
}

QString TSharkProcess::getPacketDetail(int frameNumber) {
    if (m_lastPcapPath.isEmpty() || !QFileInfo::exists(m_lastPcapPath)) {
        return "{}";
    }

    QProcess proc;
    QStringList args;
    args << "-r" << m_lastPcapPath 
         << "-Y" << QString("frame.number == %1").arg(frameNumber)
         << "-T" << "json" << "-V"; // Verbose JSON

    proc.start(m_tsharkPath, args);
    if (!proc.waitForStarted() || !proc.waitForFinished(5000)) {
        return "{\"error\": \"TShark timeout or failed to start\"}";
    }

    return QString::fromUtf8(proc.readAllStandardOutput());
}

TSharkProcess::~TSharkProcess()
{
    stopCapture();
    m_batchTimer.stop();

    // Properly shut down worker thread
    m_workerThread->quit();
    m_workerThread->wait(3000); // Wait up to 3s for thread to finish
}

void TSharkProcess::stopCapture()
{
    if (m_process->state() != QProcess::NotRunning) {
        m_userStopped = true; 
        m_process->terminate();
        // Synchronous wait: must ensure tshark exits before we proceed
        if (!m_process->waitForFinished(3000)) {
            m_process->kill();
            m_process->waitForFinished(1000);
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
        // Debug: output raw data snippet
        if (!newData.isEmpty()) {
            qDebug() << "[TShark] Raw data received, size:" << newData.size() << "snippet:" << newData.left(100);
        }
        emit dataReceivedForWorker(newData);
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
        if (m_userStopped) {
            qDebug() << "[TShark] Live capture stopped by user, exit code:" << exitCode;
            return; // Ignore errors if user manually stopped it
        }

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
    // This function is used for offline analysis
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
    
    // TShark EK format often maps _ws.col.Info to _ws_col_info (lowercase) or _ws_col_Info
    if (layers.contains("_ws_col_Info")) {
        pkt.info = getFirst(layers.value("_ws_col_Info"));
    } else if (layers.contains("_ws_col_info")) {
        pkt.info = getFirst(layers.value("_ws_col_info"));
    } else {
        // Fallback: try to find any key containing "info"
        for (const QString& key : layers.keys()) {
            if (key.contains("info", Qt::CaseInsensitive)) {
                pkt.info = getFirst(layers.value(key));
                break;
            }
        }
    }
    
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

        TSharkPacket p;
        p.frameNumber = getFirst(layers.value("frame.number")).toInt();
        p.relativeTime = getFirst(layers.value("frame.time_relative")).toDouble();
        p.protocol = getFirst(layers.value("frame.protocols"));
        p.source = getFirst(layers.value("ip.src"));
        p.destination = getFirst(layers.value("ip.dst"));
        p.info = getFirst(layers.value("_ws.col.Info"));
        p.rawDetails = layers;
        result.append(p);
    }

    return result;
}

} // namespace nccs
