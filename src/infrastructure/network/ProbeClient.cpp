#include "ProbeClient.h"
#include "common/Types.h"
#include <QDataStream>
#include <QDateTime>
#include <QFileInfo>
#include <QCoreApplication>

#include <QDir>
#include <QTimer>

namespace nccs {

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
        if (m_socket->state() == QAbstractSocket::UnconnectedState && !m_host.isEmpty()) {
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
    m_host = host;
    m_port = port;
    auto st = m_socket->state();
    if (st != QAbstractSocket::UnconnectedState) {
        return;
    }

    // 关键优化：增加接收缓冲区，防止超大报文详情 (JSON) 导致的截断
    m_socket->setReadBufferSize(1024 * 1024); // 1MB buffer
    if (host == "127.0.0.1" || host == "localhost") {
        if (m_probeProcess->state() == QProcess::NotRunning) {
            // 先尝试结束可能存在的僵尸进程
            QProcess::execute("taskkill", QStringList() << "/F" << "/IM" << "RTSPProbe.exe");
            
            QString appDir = QCoreApplication::applicationDirPath();
            emit logMessage(QString("Probe auto-start: appDir=%1").arg(appDir), "SYS");

            // 尝试在多个可能的位置寻找后端
            QStringList probePaths;
            probePaths << QDir::cleanPath(appDir + "/RTSPProbe.exe");

            // 开发目录回退：从 appDir 向上多级查找 RTSP-Analyzer - back/build/<cfg>/RTSPProbe.exe
            const QStringList cfgs = {"Debug", "RelWithDebInfo", "Release"};
            for (int up = 1; up <= 5; ++up) {
                QString prefix = appDir;
                for (int i = 0; i < up; ++i) prefix = QDir(prefix).filePath("..");
                prefix = QDir::cleanPath(prefix);
                for (const QString& cfg : cfgs) {
                    probePaths << QDir::cleanPath(prefix + "/RTSP-Analyzer - back/build/" + cfg + "/RTSPProbe.exe");
                }
            }

            // 最后尝试 PATH
            probePaths << "RTSPProbe.exe";

            for (const QString& p : probePaths) {
                emit logMessage(QString("Probe auto-start: try %1").arg(p), "DEBUG");
            }
            
            bool found = false;
            for (const QString& path : probePaths) {
                if (QFileInfo::exists(path)) {
                    QStringList args;
                    args << "--port" << QString::number(port);
                    m_probeProcess->start(path, args);
                    emit logMessage(QString("Auto-starting backend probe: %1").arg(path), "SYS");
                    found = true;
                    break;
                }
            }
            if (!found) {
                emit logMessage("Backend probe (RTSPProbe.exe) not found in local paths.", "WARN");
            }

            // 关键修复：等待探针进程真正启动
            m_probeProcess->waitForStarted(500);
        }
    }

    emit logMessage(QString("Connecting to probe at %1:%2...").arg(host).arg(port), "DEBUG");
    // 进一步延迟以确保 OS 准备好 Socket 监听
    QTimer::singleShot(800, this, [this, host, port]() {
        m_socket->connectToHost(host, port);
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
    m_socket->disconnectFromHost();
    m_heartbeatTimer->stop();
    m_reconnectTimer->stop();
    m_nextBlockSize = 0;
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
    
    // 协议头: [TotalSize(4B)] [MsgType(4B)] [UrlLen(4B)] [UrlBytes...] [IfaceLen(4B)] [IfaceBytes...]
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
    m_socket->flush(); // 强制刷新，确保重置指令第一时间到达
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
    emit connectionStatusChanged(true);
    emit logMessage("Successfully connected to external probe.", "INFO");
    m_heartbeatTimer->start();
    m_reconnectTimer->stop();
}

void ProbeClient::onDisconnected()
{
    emit connectionStatusChanged(false);
    emit logMessage("Disconnected from probe. Retrying...", "WARN");
    m_heartbeatTimer->stop();
    m_reconnectTimer->start();
    m_nextBlockSize = 0;
}

void ProbeClient::onReadyRead()
{
    while (m_socket->bytesAvailable() > 0) {
        if (m_nextBlockSize == 0) {
            if (m_socket->bytesAvailable() < sizeof(quint32)) return;
            QDataStream in(m_socket);
            in.setVersion(QDataStream::Qt_6_0);
            in >> m_nextBlockSize;
            
            if (m_nextBlockSize > 10 * 1024 * 1024) { // 超过 10MB，保护性重置
                qWarning() << "[ProbeClient] HUGE packet size detected:" << m_nextBlockSize << " resetting...";
                m_nextBlockSize = 0;
                m_socket->readAll(); // 丢弃异常数据
                return;
            }
        }

        if (m_socket->bytesAvailable() < m_nextBlockSize) {
            // 数据未到齐，返回等待
            return;
        }

        // 读取整个 payload
        QByteArray payload = m_socket->read(m_nextBlockSize);
        m_nextBlockSize = 0; 

        if (payload.size() < (int)sizeof(quint32)) continue;

        QDataStream in(payload);
        in.setVersion(QDataStream::Qt_6_0);

        quint32 type;
        in >> type;

        switch (static_cast<ProbeMessageType>(type)) {
            case ProbeMessageType::HEARTBEAT_ACK: {
                if (!in.atEnd()) {
                    QString log;
                    in >> log; 
                    if (!log.isEmpty()) emit logMessage(log, "SYS");
                }
                break;
            }
            case ProbeMessageType::PROBE_SUMMARY: {
                ProbeSummary summary;
                in >> summary;
                emit summaryReceived(summary);
                break;
            }
            case ProbeMessageType::PACKET_INDEX: {
                PacketSummary pkt;
                in >> pkt.frameNumber >> pkt.timestamp >> pkt.srcIp >> pkt.dstIp 
                   >> pkt.protocol >> pkt.length >> pkt.info >> pkt.status >> pkt.rtpSeq;
                emit packetSummaryReceived(pkt);
                break;
            }
            case ProbeMessageType::PACKET_DETAIL: {
                uint64_t frameNum;
                QString json;
                in >> frameNum >> json;
                // 日志记录超大 JSON
                if (json.length() > 50000) {
                    qDebug() << "[ProbeClient] Received LARGE packet detail for frame" << frameNum << "size:" << json.length();
                }
                emit packetDetailReceived(frameNum, json);
                break;
            }
            case ProbeMessageType::MEDIA_INFO: {
                MediaStreamInfo info;
                in >> info.codec >> info.width >> info.height >> info.fps 
                   >> info.profile >> info.level >> info.extra;
                emit mediaInfoReceived(info);
                break;
            }
            default:
                emit logMessage(QString("Unknown message type from probe: %1").arg(type), "WARN");
                break;
        }
    }
}

void ProbeClient::onError(QAbstractSocket::SocketError socketError)
{
    Q_UNUSED(socketError);
    emit logMessage(QString("Socket error: %1").arg(m_socket->errorString()), "ERROR");
    m_reconnectTimer->start();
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
