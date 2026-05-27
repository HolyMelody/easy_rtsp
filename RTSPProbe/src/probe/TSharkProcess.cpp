#include "TSharkProcess.h"
#include "TSharkBatchDispatcher.h"
#include "TSharkCommandBuilder.h"
#include "TSharkJsonParser.h"
#include "TSharkProcessRunner.h"
#include "TSharkParserWorker.h"
#include <QDebug>
#include <QFileInfo>
#include <QHash>
#include <QNetworkAddressEntry>
#include <QCoreApplication>
#include <QVariant>
#include <QStandardPaths>

#ifdef Q_OS_WIN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <iphlpapi.h>
#pragma comment(lib, "iphlpapi.lib")
#endif

namespace nccs {

namespace {

#ifdef Q_OS_WIN
// Enumerate Windows adapters once and return an IfIndex -> adapter-GUID map.
// QNetworkInterface::name() does not expose the GUID on Windows, so we cross-reference
// via the iphlpapi index here. The map is intended to be built once per detection pass.
QHash<ULONG, QString> buildIfIndexToGuidMap()
{
    QHash<ULONG, QString> result;
    ULONG outBufLen = 15000;
    QByteArray buffer;
    buffer.resize(static_cast<int>(outBufLen));
    IP_ADAPTER_ADDRESSES* addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
    ULONG rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_PREFIX, nullptr, addresses, &outBufLen);
    if (rc == ERROR_BUFFER_OVERFLOW) {
        buffer.resize(static_cast<int>(outBufLen));
        addresses = reinterpret_cast<IP_ADAPTER_ADDRESSES*>(buffer.data());
        rc = GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_PREFIX, nullptr, addresses, &outBufLen);
    }
    if (rc != NO_ERROR) {
        qWarning() << "[TShark] GetAdaptersAddresses failed:" << rc;
        return result;
    }

    for (IP_ADAPTER_ADDRESSES* current = addresses; current; current = current->Next) {
        const QString adapterName = QString::fromLatin1(current->AdapterName).trimmed().toLower();
        if (adapterName.isEmpty()) continue;
        // QNetworkInterface::index() reports the IPv4 IfIndex on Windows; the subnet match
        // upstream only fires for IPv4 entries, so keying on IfIndex (not Ipv6IfIndex) is correct.
        result.insert(current->IfIndex, adapterName);
    }
    return result;
}
#endif

} // namespace

TSharkProcess::TSharkProcess(QObject* parent)
    : QObject(parent)
    , m_tsharkPath("tshark") // Default to PATH
    , m_process(new QProcess(this))
    , m_batchDispatcher(new TSharkBatchDispatcher(this))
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

    // Note: we used to connect QThread::finished -> deleteLater on the worker,
    // but the worker thread's event loop is already gone by the time finished()
    // fires, so deleteLater never runs. ~TSharkProcess deletes the worker
    // explicitly after joining the thread.
    connect(this, &TSharkProcess::dataReceivedForWorker, m_worker, &TSharkParserWorker::processData);
    connect(this, &TSharkProcess::resetWorker, m_worker, &TSharkParserWorker::reset);
    
    // Connect worker's parsed packet signal
    connect(m_worker, &TSharkParserWorker::packetParsed, this, [this](const TSharkPacket& pkt) {
        // Strip rawDetails (QJsonObject, 2-10KB) before it enters the batch queue
        // or crosses thread boundaries. All needed fields are pre-extracted in
        // TSharkPacket (rtpPayloadHex, info, protocol, etc.).
        TSharkPacket localPkt = pkt;
        localPkt.rawDetails = QJsonObject();

        bool batchEnabled = qApp->property("expert.batch.enabled").isValid() ?
                           qApp->property("expert.batch.enabled").toBool() : true;

        if (batchEnabled) {
            m_batchDispatcher->enqueue(localPkt);
        } else {
            emit packetReceived(localPkt);
        }
    });
    connect(m_batchDispatcher, &TSharkBatchDispatcher::packetsReady,
            this, &TSharkProcess::packetsReceivedBatch);

    m_workerThread->start();

    connect(m_process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, &TSharkProcess::onProcessFinished);
    connect(m_process, &QProcess::readyReadStandardOutput,
            this, &TSharkProcess::onReadyReadStandardOutput);
    connect(m_process, &QProcess::readyReadStandardError,
            this, &TSharkProcess::onReadyReadStandardError);

    int interval = qApp->property("expert.batch.interval_ms").toInt();
    bool batchEnabled = qApp->property("expert.batch.enabled").isValid() ? 
                       qApp->property("expert.batch.enabled").toBool() : true;
    if (batchEnabled) {
        m_batchDispatcher->start(interval);
    }
}

void TSharkProcess::setBatchInterval(int ms)
{
    m_batchDispatcher->setInterval(ms);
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

    const QStringList arguments = TSharkCommandBuilder::offlineAnalysisArgs(filePath, filter);

    qDebug() << "[TShark] Starting offline analysis:" << arguments.join(" ");
    QString error;
    if (!TSharkProcessRunner::start(m_process, m_tsharkPath, arguments, &error)) {
        emit errorOccurred(error);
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
    m_batchDispatcher->setMaxPendingPackets(count);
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

#ifdef Q_OS_WIN
    const QHash<ULONG, QString> ifIndexToGuid = buildIfIndexToGuidMap();
#endif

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
                QString windowsGuid;
#ifdef Q_OS_WIN
                windowsGuid = ifIndexToGuid.value(static_cast<ULONG>(iface.index()));
#endif

                qDebug() << "[TShark] Subnet match:" << hostIp << "<->" << entry.ip().toString()
                         << "on" << iface.humanReadableName()
                         << "guid:" << windowsGuid
                         << "name:" << iface.name();

                if (!windowsGuid.isEmpty() && m_ifaceMacToIndex.contains(windowsGuid)) {
                    QString idx = m_ifaceMacToIndex[windowsGuid];
                    qDebug() << "[TShark] Matched by interface GUID -> index" << idx;
                    return idx;
                }

                // Fallback: Windows localized adapter names (e.g. zh-CN "无线网络") don't match
                // the GUID-keyed cache, so do a soft description match against m_interfaceList.
                const QString humanName = iface.humanReadableName();
                for (const QString& line : m_interfaceList) {
                    if (line.contains(humanName, Qt::CaseInsensitive) ||
                        (humanName.contains("Ethernet", Qt::CaseInsensitive) && line.contains("Ethernet", Qt::CaseInsensitive)) ||
                        (humanName.contains("WLAN") && (line.contains("WLAN", Qt::CaseInsensitive) || line.contains("Wi-Fi", Qt::CaseInsensitive) || line.contains("鏃犵嚎", Qt::CaseInsensitive))) ||
                        (humanName.contains("鏃犵嚎") && (line.contains("WLAN", Qt::CaseInsensitive) || line.contains("Wi-Fi", Qt::CaseInsensitive)))) {
                        int dotPos = line.indexOf('.');
                        if (dotPos > 0) {
                            QString idx = line.left(dotPos).trimmed();
                            qDebug() << "[TShark] Matched by description match (" << humanName << ") -> index" << idx;
                            return idx;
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
    m_batchDispatcher->clear();
    emit resetWorker();
    
    m_userStopped = false; // Reset flag for new capture
    m_batchDispatcher->setStopped(false);
    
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

    const QStringList arguments = TSharkCommandBuilder::liveCaptureArgs(interfaceName, filter, m_tsharkBufferSize);

    qDebug() << "[TShark] Starting live capture:" << arguments.join(" ");
    QString error;
    if (!TSharkProcessRunner::start(m_process, m_tsharkPath, arguments, &error)) {
        emit errorOccurred(error);
        return false;
    }
    return true;
}

QString TSharkProcess::getPacketDetail(int frameNumber) {
    if (m_lastPcapPath.isEmpty() || !QFileInfo::exists(m_lastPcapPath)) {
        return "{}";
    }

    QProcess proc;
    const QStringList args = TSharkCommandBuilder::packetDetailArgs(m_lastPcapPath, frameNumber);

    if (!TSharkProcessRunner::start(&proc, m_tsharkPath, args, nullptr) || !proc.waitForFinished(5000)) {
        return "{\"error\": \"TShark timeout or failed to start\"}";
    }

    return QString::fromUtf8(proc.readAllStandardOutput());
}

TSharkProcess::~TSharkProcess()
{
    // Break every signal path BEFORE tearing members down. Without this, queued
    // events posted just before destruction can land on a half-destroyed object
    // and trip MSVC CRT debug asserts (e.g. invalid file handle in QProcess pipes).
    if (m_process) {
        m_process->disconnect(this);
    }
    if (m_batchDispatcher) {
        m_batchDispatcher->disconnect(this);
    }
    if (m_worker) {
        // Disconnect worker FIRST to prevent it from emitting any more signals
        // that could create QMetaCallEvents in the worker thread's event queue.
        m_worker->disconnect();
        disconnect(this, nullptr, m_worker, nullptr);
        disconnect(m_worker, nullptr, this, nullptr);
    }

    stopCapture();
    m_batchDispatcher->stop();

    // Worker lives on m_workerThread with no QObject parent, so the
    // QThread::finished -> deleteLater chain never fires (event loop has
    // already exited when finished() is emitted). Join, then delete it
    // explicitly to avoid the leak.
    m_workerThread->quit();
    if (!m_workerThread->wait(3000)) {
        qWarning() << "[TSharkProcess] Worker thread did not exit in 3s, terminating";
        m_workerThread->terminate();
        m_workerThread->wait(1000);
    }

    if (m_worker) {
        delete m_worker;
        m_worker = nullptr;
    }
}

void TSharkProcess::stopCapture()
{
    if (m_process->state() != QProcess::NotRunning) {
        m_userStopped = true; 
        m_batchDispatcher->setStopped(true);
        TSharkProcessRunner::stop(m_process);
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

    QVector<TSharkPacket> packets = TSharkJsonParser::parsePackets(m_outputBuffer);
    emit analysisFinished(packets);
}

} // namespace nccs
