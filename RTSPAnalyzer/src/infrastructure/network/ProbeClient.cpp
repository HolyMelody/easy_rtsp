#include "ProbeClient.h"
#include "common/Types.h"
#include <QDataStream>
#include <QDateTime>
#include <QFileInfo>
#include <QCoreApplication>

#include <QDir>
#include <QTimer>
#include <QtEndian>

// 鍚庣 sendFrame 浣跨敤鐨勪簩杩涘埗甯уご鏍煎紡锛堜笌鍚庣 common/Protocol.h 瀵归綈锛?
namespace probe_protocol {
    const uint32_t MAGIC_NUM = 0x52545350; // "RTSP" in HEX
    #pragma pack(push, 1)
    struct FrameHeader {
        uint32_t magic;      // MAGIC_NUM
        uint32_t length;     // Total frame length (including header)
        uint32_t type;       // MessageType
    };
    #pragma pack(pop)
}

#ifdef Q_OS_WIN
#include <windows.h>
#include <shellapi.h>
#endif

namespace nccs {

#ifdef Q_OS_WIN
static bool isRunningAsAdmin()
{
    BOOL isAdmin = FALSE;
    PSID adminGroup = nullptr;
    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(&ntAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS,
                                  0, 0, 0, 0, 0, 0, &adminGroup)) {
        CheckTokenMembership(nullptr, adminGroup, &isAdmin);
        FreeSid(adminGroup);
    }
    return isAdmin == TRUE;
}

static bool startProcessElevated(const QString& exePath, const QStringList& args)
{
    // 浣跨敤 PowerShell 寮哄埗瑙﹀彂 UAC 鎻愭潈
    QString params;
    for (const QString& a : args) {
        if (!params.isEmpty()) params += ' ';
        params += "\\\"" + a + "\\\""; // 杞箟鍙屽紩鍙风粰 PowerShell
    }

    QString command = QString("Start-Process -FilePath '%1' -ArgumentList '%2' -Verb RunAs")
                      .arg(QDir::toNativeSeparators(exePath))
                      .arg(params);

    return QProcess::startDetached("powershell", {"-Command", command});
}
#endif

ProbeClient::ProbeClient(QObject* parent)
    : QObject(parent)
    , m_socket(new QTcpSocket(this))
    , m_heartbeatTimer(new QTimer(this))
    , m_reconnectTimer(new QTimer(this))
    , m_port(9999)
    , m_probeProcess(new QProcess(this))
{
    connect(m_socket, &QTcpSocket::connected, this, &ProbeClient::onConnected);
    connect(m_socket, &QTcpSocket::disconnected, this, &ProbeClient::onDisconnected);
    connect(m_socket, &QTcpSocket::readyRead, this, &ProbeClient::onReadyRead);
    connect(m_socket, &QTcpSocket::errorOccurred, this, &ProbeClient::onError);

    connect(m_probeProcess, &QProcess::errorOccurred, this, &ProbeClient::onProbeProcessError);
    connect(m_probeProcess, &QProcess::finished, this, &ProbeClient::onProbeProcessFinished);

    m_heartbeatTimer->setInterval(5000); // 5s heartbeat
    connect(m_heartbeatTimer, &QTimer::timeout, this, &ProbeClient::sendHeartbeat);

    m_reconnectTimer->setInterval(3000); // 3s retry
    m_reconnectTimer->setSingleShot(true);
    connect(m_reconnectTimer, &QTimer::timeout, this, [this]() {
        if (!m_shuttingDown &&
            m_socket->state() == QAbstractSocket::UnconnectedState &&
            !m_host.isEmpty()) {
            connectToProbe(m_host, m_port);
        }
    });
}

ProbeClient::~ProbeClient()
{
    disconnectFromProbe();
}

void ProbeClient::connectToProbe(const QString& host, quint16 port)
{
    m_shuttingDown = false;
    m_host = host;
    m_port = port;
    auto st = m_socket->state();
    if (st != QAbstractSocket::UnconnectedState) {
        if (st == QAbstractSocket::ConnectingState) {
            emit logMessage("Connection already in progress...", "DEBUG");
        }
        return;
    }

    // 鍏抽敭浼樺寲锛氭帴鏀剁紦鍐插尯
    m_socket->setReadBufferSize(1024 * 1024); // 1MB buffer

    if (host == "127.0.0.1" || host == "localhost") {
        // 鍏堟帰娴嬬鍙ｆ槸鍚﹀凡鍦ㄧ洃鍚紙鍚庣鍙兘宸茬粡鍦ㄨ繍琛岋級
        // 杩欐牱閬垮厤閲嶅鍚姩 RTSPProbe.exe 瀵艰嚧绔彛鍐茬獊
        bool probeAlreadyRunning = false;
        {
            QTcpSocket testSocket;
            testSocket.connectToHost("127.0.0.1", port);
            probeAlreadyRunning = testSocket.waitForConnected(300);
            if (probeAlreadyRunning) {
                testSocket.disconnectFromHost();
                if (testSocket.state() != QAbstractSocket::UnconnectedState) {
                    testSocket.waitForDisconnected(200);
                }
            }
        }

        if (m_probeProcess->state() == QProcess::NotRunning && !probeAlreadyRunning) {
            emit logMessage("Checking for existing Probe instance...", "SYS");
            
            QString appDir = QCoreApplication::applicationDirPath();
            QStringList probePaths;
            probePaths << QDir::cleanPath(appDir + "/RTSPProbe.exe");

            const QStringList cfgs = {"Debug", "RelWithDebInfo", "Release"};
            for (int up = 0; up <= 5; ++up) {
                QString prefix = appDir;
                for (int i = 0; i < up; ++i) {
                    prefix = QDir(prefix).filePath("..");
                }
                prefix = QDir::cleanPath(prefix);
                probePaths << QDir::cleanPath(prefix + "/build/bin/RTSPProbe.exe");
                for (const QString& cfg : cfgs) {
                    probePaths << QDir::cleanPath(prefix + "/build/bin/" + cfg + "/RTSPProbe.exe");
                }
                probePaths << QDir::cleanPath(prefix + "/RTSPProbe/build/bin/RTSPProbe.exe");
                for (const QString& cfg : cfgs) {
                    probePaths << QDir::cleanPath(prefix + "/RTSPProbe/build/bin/" + cfg + "/RTSPProbe.exe");
                }
            }
            probePaths << "RTSPProbe.exe";

            bool found = false;
            for (const QString& path : probePaths) {
                if (QFileInfo::exists(path)) {
                    QStringList args;
                    args << "--port" << QString::number(port);

#ifdef Q_OS_WIN
                    // If the probe requires admin (manifest), QProcess cannot trigger UAC.
                    // Use ShellExecute("runas") when NOT already elevated.
                    if (!isRunningAsAdmin()) {
                        const bool ok = startProcessElevated(path, args);
                        if (!ok) {
                            DWORD err = GetLastError();
                            // 1223 = The operation was canceled by the user.
                            if (err == ERROR_CANCELLED) {
                                emit logMessage("Backend probe start was cancelled by user (UAC denied).", "WARN");
                            } else {
                                emit logMessage(QString("Backend probe failed to start elevated (err=%1). Check permissions/AV.").arg(err), "ERROR");
                            }
                        } else {
                            emit logMessage(QString("Auto-starting backend probe (elevated): %1").arg(path), "SYS");
                            // ShellExecuteEx 鍚姩闇€瑕佹洿闀挎椂闂达紙UAC 寮圭獥 + 杩涚▼鍒濆鍖栵級
                            // 缁欏悗绔?2 绉掑惎鍔ㄦ椂闂村啀杩炴帴
                            QTimer::singleShot(2000, this, [this, host, port]() {
                                if (m_socket->state() == QAbstractSocket::UnconnectedState) {
                                    m_socket->connectToHost(host, port);
                                }
                            });
                            return; // 涓嶈蛋涓嬮潰鐨?500ms 杩炴帴锛屾敼鐢?2000ms
                        }
                    } else {
                        m_probeProcess->start(path, args);
                        emit logMessage(QString("Auto-starting backend probe: %1").arg(path), "SYS");
                        m_probeProcess->waitForStarted(1000);
                    }
#else
                    m_probeProcess->start(path, args);
                    emit logMessage(QString("Auto-starting backend probe: %1").arg(path), "SYS");
                    m_probeProcess->waitForStarted(1000);
#endif
                    found = true;
                    break;
                }
            }

            if (!found) {
                m_probeBinaryMissing = true;
                emit logMessage("RTSPProbe.exe not found. Deep Diagnosis cannot start because the backend binary is missing.", "ERROR");
                emit logMessage("Expected backend location: the root build/bin output or RTSPProbe/build/bin output in this workspace.", "WARN");
                return;
            }
        } else if (probeAlreadyRunning) {
            emit logMessage("Probe already running on port " + QString::number(port) + ", connecting directly...", "SYS");
        }
    }

    emit logMessage(QString("Connecting to probe at %1:%2...").arg(host).arg(port), "DEBUG");
    QTimer::singleShot(500, this, [this, host, port]() {
        if (m_socket->state() == QAbstractSocket::UnconnectedState) {
            m_socket->connectToHost(host, port);
        }
    });
}

void ProbeClient::sendSubscribeDiagnosis()
{
    if (!isConnected()) return;

    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);

    out << (quint32)sizeof(quint32) << (quint32)ProbeMessageType::SUBSCRIBE_DIAGNOSIS;
    m_socket->write(block);
    emit logMessage("Sent SUBSCRIBE_DIAGNOSIS", "CMD");
}

void ProbeClient::disconnectFromProbe()
{
    m_heartbeatTimer->stop();
    m_reconnectTimer->stop();
    m_shuttingDown = true;
    m_nextBlockSize = 0;

    // Drain any pending STOP_CAPTURE / RESET_CAPTURE we just wrote, then ask
    // for a graceful FIN. abort() used to be called here, which discards the
    // write buffer AND sends RST — the probe saw an abrupt reset before our
    // STOP/RESET messages reached it, then got killed mid-cleanup below.
    if (m_socket->state() == QAbstractSocket::ConnectedState) {
        m_socket->flush();
        m_socket->disconnectFromHost();
        if (m_socket->state() != QAbstractSocket::UnconnectedState) {
            m_socket->waitForDisconnected(500);
        }
    }
    if (m_socket->state() != QAbstractSocket::UnconnectedState) {
        m_socket->abort();
    }

    if (m_probeProcess->state() != QProcess::NotRunning) {
        m_probeProcess->terminate();
        // The probe needs ~1s to tear down its tshark live capture cleanly.
        // The old 1.5s budget often expired mid-cleanup and forced a kill,
        // which tripped MSVC CRT debug asserts on the probe side.
        if (!m_probeProcess->waitForFinished(3000)) {
            m_probeProcess->kill();
            m_probeProcess->waitForFinished(1500);
        }
    }
}

bool ProbeClient::isConnected() const
{
    return m_socket->state() == QAbstractSocket::ConnectedState;
}

bool ProbeClient::isConnecting() const
{
    return m_socket->state() == QAbstractSocket::ConnectingState
        || m_socket->state() == QAbstractSocket::HostLookupState;
}

void ProbeClient::sendStartCapture(const QString& url, const QString& interfaceName)
{
    if (!isConnected()) {
        qDebug() << "[ProbeClient] sendStartCapture SKIPPED - not connected!";
        return;
    }

    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);

    QByteArray urlBytes = url.toUtf8();
    QByteArray ifaceBytes = interfaceName.toUtf8();
    
    // 鍗忚澶? [TotalSize(4B)] [MsgType(4B)] [UrlLen(4B)] [UrlBytes...] [IfaceLen(4B)] [IfaceBytes...]
    quint32 msgType = (quint32)ProbeMessageType::START_CAPTURE;
    quint32 urlLen = (quint32)urlBytes.size();
    quint32 ifaceLen = (quint32)ifaceBytes.size();
    
    // TotalSize = MsgType(4) + UrlLen(4) + urlBytes + IfaceLen(4) + ifaceBytes
    quint32 totalSize = sizeof(quint32) + sizeof(quint32) + urlLen + sizeof(quint32) + ifaceLen;

    out << totalSize << msgType << urlLen;
    out.writeRawData(urlBytes.constData(), urlLen);
    out << ifaceLen;
    if (ifaceLen > 0) {
        out.writeRawData(ifaceBytes.constData(), ifaceLen);
    }

    m_socket->write(block);
    qDebug() << "[ProbeClient] SENT START_CAPTURE for" << url << "on interface" << interfaceName << "blockSize:" << block.size();
    emit logMessage(QString("Sent START_CAPTURE for %1 (Interface: %2)").arg(url, interfaceName.isEmpty() ? "AUTO" : interfaceName), "CMD");
}

void ProbeClient::sendStopCapture()
{
    if (!isConnected()) return;

    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);

    out << (quint32)sizeof(quint32) << (quint32)ProbeMessageType::STOP_CAPTURE;
    m_socket->write(block);
    emit logMessage("Sent STOP_CAPTURE", "CMD");
}

void ProbeClient::sendResetCapture()
{
    if (!isConnected()) return;

    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);

    out << (quint32)sizeof(quint32) << (quint32)ProbeMessageType::RESET_CAPTURE;
    m_socket->write(block);
    m_socket->flush(); // 寮哄埗鍒锋柊锛岀‘淇濋噸缃寚浠ょ涓€鏃堕棿鍒拌揪
    emit logMessage("Sent RESET_CAPTURE (Force Cleanup)", "CMD");
}

void ProbeClient::requestPacketDetail(uint64_t frameNumber)
{
    if (!isConnected()) return;

    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);

    out << (quint32)0 << (quint32)ProbeMessageType::GET_DETAIL;
    out << (quint64)frameNumber;

    out.device()->seek(0);
    out << (quint32)(block.size() - sizeof(quint32));

    m_socket->write(block);
}

void ProbeClient::onConnected()
{
    if (m_shuttingDown) {
        m_socket->abort();
        return;
    }

    m_reconnectAttempts = 0;
    emit connectionStatusChanged(true);
    emit logMessage("Successfully connected to external probe.", "INFO");
    m_heartbeatTimer->start();
    m_reconnectTimer->stop();
}

void ProbeClient::onDisconnected()
{
    emit connectionStatusChanged(false);
    m_heartbeatTimer->stop();
    m_nextBlockSize = 0;

    if (m_shuttingDown) {
        emit logMessage("Probe connection closed.", "INFO");
        return;
    }

    if (m_probeBinaryMissing) {
        emit logMessage("Probe backend binary is missing. Auto-reconnect stopped.", "ERROR");
        return;
    }

    ++m_reconnectAttempts;
    if (m_reconnectAttempts > 5) {
        emit logMessage("Probe reconnect limit reached. Waiting for manual restart or a valid backend binary.", "ERROR");
        return;
    }

    emit logMessage(QString("Disconnected from probe. Retrying (%1/5)...").arg(m_reconnectAttempts), "WARN");
    m_reconnectTimer->start();
}

void ProbeClient::onReadyRead()
{
    while (m_socket->bytesAvailable() > 0) {
        if (m_socket->bytesAvailable() < 4) return;

        // Peek 鍓?瀛楄妭锛堝師鐢熷瓧鑺傚簭锛?
        uint32_t rawFirstWord;
        m_socket->peek(reinterpret_cast<char*>(&rawFirstWord), 4);

        // 1. 妫€鏌ユ槸鍚︿负鍚庣鐨?FrameHeader 浜岃繘鍒舵牸寮?(MAGIC_NUM, 鍘熺敓瀛楄妭搴?
        //    鍚庣 sendFrame 鐢?writeRawData 鍐欏叆锛屾墍浠ユ槸 native endian
        if (rawFirstWord == probe_protocol::MAGIC_NUM) {
            if (m_socket->bytesAvailable() < (int)sizeof(probe_protocol::FrameHeader)) return;

            probe_protocol::FrameHeader header;
            m_socket->peek(reinterpret_cast<char*>(&header), sizeof(header));

            if (m_socket->bytesAvailable() < (qint64)header.length) return;

            QByteArray frame = m_socket->read(header.length);
            QByteArray payload = frame.mid(sizeof(probe_protocol::FrameHeader));

            quint32 typeInt = header.type;
            static quint64 frameHeaderLogCount = 0;
            ++frameHeaderLogCount;
            if (frameHeaderLogCount <= 5 || frameHeaderLogCount % 500 == 0) {
                qDebug() << "[ProbeClient] RECV FrameHeader Type:" << typeInt
                         << "PayloadSize:" << payload.size()
                         << "count:" << frameHeaderLogCount;
            }

            processMessage(static_cast<ProbeMessageType>(typeInt), payload);
            continue;
        }

        // 2. 鏃х殑 QDataStream 鏍煎紡 (Size + Type + Payload, 澶х搴?
        uint32_t firstWordBE = qFromBigEndian(rawFirstWord);

        if (m_nextBlockSize == 0) {
            m_nextBlockSize = firstWordBE;
        }

        if (m_socket->bytesAvailable() < (qint64)m_nextBlockSize) return;

        QByteArray payload;
        payload.reserve(m_nextBlockSize);
        while (payload.size() < (int)m_nextBlockSize) {
            QByteArray chunk = m_socket->read(m_nextBlockSize - payload.size());
            if (chunk.isEmpty()) break;
            payload.append(chunk);
        }
        m_nextBlockSize = 0;

        if (payload.size() < 4) continue;

        QDataStream in(payload);
        in.setVersion(QDataStream::Qt_6_0);

        quint32 typeInt;
        in >> typeInt;

        static quint64 qDataStreamLogCount = 0;
        ++qDataStreamLogCount;
        if (qDataStreamLogCount <= 5 || qDataStreamLogCount % 500 == 0) {
            qDebug() << "[ProbeClient] RECV QDataStream Type:" << typeInt
                     << "Size:" << payload.size()
                     << "count:" << qDataStreamLogCount;
        }

        processMessage(static_cast<ProbeMessageType>(typeInt), payload.mid(4));
    }
}

void ProbeClient::processMessage(ProbeMessageType type, const QByteArray& payload)
{
    QDataStream in(payload);
    in.setVersion(QDataStream::Qt_6_0);

    switch (type) {
        case ProbeMessageType::PACKET_INDEX: {
            nccs::PacketSummary pkt;
            in >> pkt.frameNumber >> pkt.timestamp >> pkt.srcIp >> pkt.dstIp >> pkt.protocol >> pkt.length >> pkt.info;

            // 琛ュ叏 v2.0 瀛楁: status (quint8), rtp_seq (quint16)
            if (!in.atEnd()) {
                quint8 status;
                quint16 rtpSeq;
                in >> status >> rtpSeq;
                pkt.status = status;
                pkt.rtpSeq = rtpSeq;

                // Shadow Signal Upgrade: 鏍规嵁 Probe 鐨?status 璁剧疆 healthStatus
                // status: 0=Normal, 1=Loss, 2=Disorder, 3=Duplicate
                if (status == 1) {
                    pkt.healthStatus = nccs::PacketSummary::CRITICAL;
                    pkt.hasSeqGap = true;
                    pkt.lossCount = 1;
                } else if (status == 2) {
                    pkt.healthStatus = nccs::PacketSummary::DAMAGED;
                    pkt.hasSeqGap = true;
                } else if (status == 3) {
                    pkt.healthStatus = nccs::PacketSummary::DAMAGED;
                }

                // --- 璇嗗埆淇濇椿淇′护 ---
                if (pkt.protocol == "RTSP") {
                    if (pkt.info.contains("GET_PARAMETER", Qt::CaseInsensitive) || 
                        pkt.info.contains("OPTIONS", Qt::CaseInsensitive)) {
                        // 濡傛灉 info 姣旇緝鐭紝閫氬父鎰忓懗鐫€娌℃湁 Body锛屾槸蹇冭烦
                        if (pkt.length < 200) { 
                            pkt.isKeepAlive = true;
                        }
                    }
                }
            }

            // 琛ュ叏 v3.0 瀛楁: videoFrameNo + 璇婃柇瀛楁
            if (!in.atEnd()) {
                quint64 videoFrameNo;
                in >> videoFrameNo;
                pkt.videoFrameNo = static_cast<uint64_t>(videoFrameNo);
            }
            if (!in.atEnd()) {
                quint8 hasSeqGap; quint16 lossCount; quint8 naluType;
                quint8 isKeyframe; quint8 fuStart; quint8 fuEnd; quint8 isComplete;
                qint32 healthInt;
                in >> hasSeqGap >> lossCount >> naluType >> isKeyframe
                   >> fuStart >> fuEnd >> isComplete >> healthInt;
                pkt.hasSeqGap = (hasSeqGap != 0);
                pkt.lossCount = lossCount;
                pkt.naluType = naluType;
                pkt.isKeyframe = (isKeyframe != 0);
                pkt.fuStart = (fuStart != 0);
                pkt.fuEnd = (fuEnd != 0);
                pkt.isComplete = (isComplete != 0);
                if (healthInt >= 0 && healthInt <= 2) {
                    pkt.healthStatus = static_cast<nccs::PacketSummary::Health>(healthInt);
                }
            }

            if (in.status() == QDataStream::ReadPastEnd) {
                qDebug() << "[ProbeClient] PACKET_INDEX parse warning: ReadPastEnd";
            }

            emit packetSummaryReceived(pkt);
            break;
        }
        case ProbeMessageType::PROBE_SUMMARY: {
            qint64 timestampMs;
            double pps;
            double bitrateKbps, packetLossRate, jitterMs;
            QMap<QString, double> protoDist;
            bool hasSignalingError, hasHighLatency;
            double watermark;
            quint32 overflows, underflows;

            in >> timestampMs >> pps >> bitrateKbps >> packetLossRate >> jitterMs
               >> protoDist >> hasSignalingError >> hasHighLatency
               >> watermark >> overflows >> underflows;

            nccs::ProbeSummary summary;
            summary.pps = pps;
            summary.bitrateKbps = bitrateKbps;
            summary.packetLossRate = packetLossRate;
            summary.jitterMs = jitterMs;
            emit summaryReceived(summary);
            break;
        }
        case ProbeMessageType::PACKET_DETAIL: {
            quint64 frameId;
            QString json;
            in >> frameId >> json;
            emit packetDetailReceived(frameId, json);
            break;
        }
        case ProbeMessageType::HEARTBEAT_ACK: {
            QString text;
            if (!in.atEnd()) {
                in >> text;
            }
            if (text.isEmpty() && !payload.isEmpty()) {
                text = QString::fromUtf8(payload);
            }
            QString level = "DEBUG";
            if (!text.isEmpty()) {
                const QString normalized = text.trimmed();
                if (normalized.startsWith("ERROR:", Qt::CaseInsensitive)) {
                    level = "ERROR";
                } else if (normalized.startsWith("WARN:", Qt::CaseInsensitive)) {
                    level = "WARN";
                }
            }
            emit logMessage(QString("Heartbeat ACK received") + (text.isEmpty() ? "" : ": " + text), level);
            break;
        }
        case ProbeMessageType::MEDIA_INFO: {
            nccs::MediaStreamInfo mediaInfo;
            in >> mediaInfo.codec >> mediaInfo.profile >> mediaInfo.level
               >> mediaInfo.width >> mediaInfo.height >> mediaInfo.fps;
            emit mediaInfoReceived(mediaInfo);
            break;
        }
        default:
            qDebug() << "[ProbeClient] Unknown message type:" << static_cast<uint32_t>(type);
            break;
    }
}

void ProbeClient::onError(QAbstractSocket::SocketError socketError)
{
    Q_UNUSED(socketError);
    emit logMessage(QString("Socket error: %1").arg(m_socket->errorString()), "ERROR");
    if (!m_shuttingDown && !m_probeBinaryMissing && m_reconnectAttempts <= 5) {
        ++m_reconnectAttempts;
        m_reconnectTimer->start();
    }
}

void ProbeClient::onProbeProcessError(QProcess::ProcessError error)
{
    QString errStr;
    switch (error) {
        case QProcess::FailedToStart: errStr = "Failed to start (binary missing or permission denied)"; break;
        case QProcess::Crashed: errStr = "Crashed (Segmentation fault or heap corruption)"; break;
        case QProcess::Timedout: errStr = "Timed out"; break;
        case QProcess::WriteError: errStr = "Write error"; break;
        case QProcess::ReadError: errStr = "Read error"; break;
        default: errStr = "Unknown error"; break;
    }
    emit logMessage(QString("Backend Probe Process Error: %1").arg(errStr), "ERROR");
}

void ProbeClient::onProbeProcessFinished(int exitCode, QProcess::ExitStatus exitStatus)
{
    if (m_shuttingDown) {
        emit logMessage(QString("Backend Probe Process exited during shutdown with code %1").arg(exitCode), "INFO");
        return;
    }

    if (exitStatus == QProcess::CrashExit) {
        emit logMessage(QString("Backend Probe Process CRASHED with code %1").arg(exitCode), "ERROR");
    } else {
        emit logMessage(QString("Backend Probe Process exited normally with code %1").arg(exitCode), "INFO");
    }
}

void ProbeClient::sendHeartbeat()
{
    if (!isConnected()) return;

    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);

    out << (quint32)sizeof(quint32) << (quint32)ProbeMessageType::HEARTBEAT;
    m_socket->write(block);
}

} // namespace nccs
