#include "TSharkProcess.h"
#include "TSharkParserWorker.h"
#include <QDebug>
#include <QFileInfo>
#include <QNetworkAddressEntry>
#include <QCoreApplication>
#include <QVariant>

namespace nccs {

TSharkProcess::TSharkProcess(QObject* parent)
    : QObject(parent)
    , m_tsharkPath("tshark") // Default to PATH
    , m_process(new QProcess(this))
    , m_worker(new TSharkParserWorker())
{
    // Initialize worker thread
    m_worker->moveToThread(&m_workerThread);
    
    connect(&m_workerThread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(this, &TSharkProcess::dataReceivedForWorker, m_worker, &TSharkParserWorker::processData);
    connect(this, &TSharkProcess::resetWorker, m_worker, &TSharkParserWorker::reset);
    
    // Connect worker's parsed packet signal
    connect(m_worker, &TSharkParserWorker::packetParsed, this, [this](const TSharkPacket& pkt) {
        if (qApp->property("expert.batch.enabled").toBool()) {
            QMutexLocker locker(&m_pendingMutex);
            m_pendingPackets.append(pkt);
            int maxPending = qApp->property("expert.batch.max_pending_packets").toInt();
            if (maxPending <= 0) maxPending = 5000;  // MEMORY FIX: Reduced from 20000

            // Monitor queue backlog
            static int lastLogSize = 0;
            if (m_pendingPackets.size() > maxPending * 0.8 && m_pendingPackets.size() != lastLogSize) {
                lastLogSize = m_pendingPackets.size();
                qWarning() << "[TShark] Packet backlog:" << m_pendingPackets.size()
                           << "packets pending (consuming CPU/memory). Increase batch.interval_ms.";
            }

            // Evict oldest packets when queue is full (instead of silently dropping)
            while (m_pendingPackets.size() > maxPending) {
                m_pendingPackets.removeFirst();
                ++m_dropCount;
            }
        } else {
            emit packetReceived(pkt);
        }
    });

    m_workerThread.start();

    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &TSharkProcess::onProcessFinished);
    connect(m_process, &QProcess::readyReadStandardOutput,
            this, &TSharkProcess::onReadyReadStandardOutput);
    connect(m_process, &QProcess::readyReadStandardError,
            this, &TSharkProcess::onReadyReadStandardError);

    // Phase 1 Batching Setup
    int interval = qApp->property("expert.batch.interval_ms").toInt();
    if (interval <= 0) interval = 80;
    m_batchTimer.setInterval(interval);
    m_batchTimer.setTimerType(Qt::PreciseTimer);
    connect(&m_batchTimer, &QTimer::timeout, this, &TSharkProcess::flushPending);

    // 娉ㄦ剰锛歮_batchTimer 涓嶅湪鏋勯€犲嚱鏁颁腑鍚姩锛屾敼涓?startLiveCapture() 涓惎鍔?
}

TSharkProcess::~TSharkProcess()
{
    stopCapture();
    m_workerThread.quit();
    if (!m_workerThread.wait(3000)) {
        qWarning() << "[TSharkProcess] Worker thread did not stop in time; forcing shutdown.";
        m_workerThread.terminate();
        m_workerThread.wait(1000);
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

    // MEMORY FIX: Improved performance and memory monitoring
    static int logCounter = 0;
    if (++logCounter % 10 == 0) {
        qInfo() << "[PERF][P1] batch=" << batch.size()
                << "packets, dropped=" << m_dropCount
                << "total, queue_size=" << m_pendingPackets.size();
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
                // Same subnet 鈫?try to match by GUID against cached tshark -D list
                QString rawName = iface.name().toUpper(); // Windows GUIDs are usually uppercase in registry
                
                qDebug() << "[TShark] Subnet match:" << hostIp << "<->" << entry.ip().toString()
                         << "on" << iface.humanReadableName() << "rawName:" << rawName;

                // Step A: Precise matching (iface.name() often contains the GUID)
                for (auto it = m_ifaceMacToIndex.constBegin(); it != m_ifaceMacToIndex.constEnd(); ++it) {
                    QString cachedGuid = it.key().toUpper();
                    if (rawName.contains(cachedGuid) || cachedGuid.contains(rawName)) {
                        QString idx = it.value();
                        qDebug() << "[TShark] Matched by GUID similarity -> index" << idx;
                        return idx;
                    }
                }

                // Step B: Fallback to human-readable name matching
                QProcess listProc;
                listProc.start(m_tsharkPath, QStringList{"-D"});
                if (listProc.waitForStarted() && listProc.waitForFinished(5000)) {
                    QString output = QString::fromLocal8Bit(listProc.readAllStandardOutput());
                    QString humanName = iface.humanReadableName();
                    for (const QString& line : output.split('\n')) {
                        if (line.contains(humanName, Qt::CaseInsensitive)) {
                            int dotPos = line.trimmed().indexOf('.');
                            if (dotPos > 0) {
                                QString idx = line.trimmed().left(dotPos).trimmed();
                                qDebug() << "[TShark] Matched by human-readable name -> index" << idx;
                                return idx;
                            }
                        }
                    }
                }

                qDebug() << "[TShark] detectInterfaceForHost: still no match for" << iface.humanReadableName();
                return QString();
            }
        }
    }

    qDebug() << "[TShark] detectInterfaceForHost: no interface found for" << hostIp;
    return QString();
}

bool TSharkProcess::startLiveCapture(const QString& interfaceName, const QString& filter, const QString& savePath, int rtpPort)
{
    m_pendingMutex.lock();
    // m_rtpStates.clear(); // Removed, handled by worker
    m_pendingMutex.unlock();
    
    emit resetWorker();
    
    m_userStopped = false; // Reset flag for new capture

    // 鍚姩鎵瑰鐞嗗畾鏃跺櫒锛堜粠鏋勯€犲嚱鏁扮Щ鑷虫澶勶紝閬垮厤绌鸿浆锛?
    if (qApp->property("expert.batch.enabled").toBool() && !m_batchTimer.isActive()) {
        m_batchTimer.start();
    }
    
    // Ensure process is really stopped before restarting
    if (m_process->state() != QProcess::NotRunning) {
        if (!m_process->waitForFinished(1000)) {
            m_process->kill();
            m_process->waitForFinished(500);
        }
    }
    
    m_isLiveCapture = true;
    m_outputBuffer.clear();
    m_liveLineBuffer.clear();

    QStringList arguments;
    QString iface = interfaceName.trimmed();
    if (iface.isEmpty()) {
        iface = "1";
    }
    arguments << "-i" << iface;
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
    if (!savePath.isEmpty()) {
        arguments << "-w" << savePath;
        arguments << "-P" << "-l" << "-T" << "ek" << "-x";
    } else {
        // EK produces one packet JSON object per line. The live parser consumes line-delimited JSON.
        arguments << "-l" << "-T" << "ek" << "-x";
    }
    
    // Force dissection of RTSP and RTP even on non-standard ports
    // Using -o to enable heuristic RTP and -d for explicit port mapping
    arguments << "-o" << "rtp.heuristic_rtp:TRUE"
              << "-d" << "tcp.port==554,rtsp"
              << "-d" << "tcp.port==8554,rtsp";
    
    // Broad UDP port range for RTP discovery (fallback)
    arguments << "-d" << "udp.port==1000-65535,rtp";

    // [NEW] Dynamic RTP Port Injection
    if (rtpPort > 0) {
        arguments << "-d" << QString("udp.port==%1,rtp").arg(rtpPort);
    }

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
    // 鍋滄鎵瑰鐞嗗畾鏃跺櫒
    if (m_batchTimer.isActive()) {
        m_batchTimer.stop();
    }

    if (m_process->state() != QProcess::NotRunning) {
        m_userStopped = true; 
        
        qDebug() << "[TShark] Stopping capture process...";
        m_process->terminate();
        
        // Windows 涓?terminate() 鏈夋椂涓嶅寮哄姏锛岀瓑寰呬竴浼氬悗寮哄埗 kill
        if (!m_process->waitForFinished(1000)) {
            qDebug() << "[TShark] Terminate failed, killing process...";
            m_process->kill();
            m_process->waitForFinished(500);
        }
        qDebug() << "[TShark] Capture process stopped.";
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
    
    // DO NOT store rawDetails - causes massive memory leak in long-running captures
    // Each packet's complete JSON would accumulate indefinitely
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
        // DO NOT store rawDetails - causes massive memory leak
        result.append(pkt);
    }

    return result;
}

} // namespace nccs
