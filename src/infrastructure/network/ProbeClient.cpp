#include "ProbeClient.h"
#include "common/Types.h"
#include <QDataStream>
#include <QDateTime>

namespace nccs {

ProbeClient::ProbeClient(QObject* parent)
    : QObject(parent)
    , m_socket(new QTcpSocket(this))
    , m_heartbeatTimer(new QTimer(this))
    , m_reconnectTimer(new QTimer(this))
    , m_port(9999)
{
    connect(m_socket, &QTcpSocket::connected, this, &ProbeClient::onConnected);
    connect(m_socket, &QTcpSocket::disconnected, this, &ProbeClient::onDisconnected);
    connect(m_socket, &QTcpSocket::readyRead, this, &ProbeClient::onReadyRead);
    connect(m_socket, &QTcpSocket::errorOccurred, this, &ProbeClient::onError);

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
        emit logMessage(QString("Connect skipped: socket state=%1 (already connecting/connected)").arg((int)st), "DEBUG");
        return;
    }

    emit logMessage(QString("Connecting to probe at %1:%2...").arg(host).arg(port), "DEBUG");
    m_socket->connectToHost(host, port);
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

void ProbeClient::sendStartCapture(const QString& url)
{
    if (!isConnected()) {
        qDebug() << "[ProbeClient] sendStartCapture SKIPPED - not connected!";
        return;
    }

    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);

    // 后端期待的是 UTF-8 编码的原始字节流，而非 QDataStream 序列化后的 QString (带长度前缀和UTF-16)
    QByteArray urlBytes = url.toUtf8();
    
    // 协议头: [TotalSize(4B)] [MsgType(4B)] [UrlLen(4B)] [UrlBytes...]
    quint32 msgType = (quint32)ProbeMessageType::START_CAPTURE;
    quint32 urlLen = (quint32)urlBytes.size();
    quint32 totalSize = sizeof(quint32) + sizeof(quint32) + urlLen;

    out << totalSize << msgType << urlLen;
    out.writeRawData(urlBytes.constData(), urlLen);

    m_socket->write(block);
    qDebug() << "[ProbeClient] SENT START_CAPTURE for" << url << "blockSize:" << block.size();
    emit logMessage(QString("Sent START_CAPTURE for %1").arg(url), "CMD");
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
    QDataStream in(m_socket);
    in.setVersion(QDataStream::Qt_6_0);

    while (m_socket->bytesAvailable() > 0) {
        if (m_nextBlockSize == 0) {
            if (m_socket->bytesAvailable() < sizeof(quint32)) return;
            in >> m_nextBlockSize;
        }

        if (m_socket->bytesAvailable() < m_nextBlockSize) return;

        quint32 type;
        in >> type;

        // qDebug() << "[ProbeClient] Received msg type:" << type << "size:" << m_nextBlockSize << "bytesAvail:" << m_socket->bytesAvailable();

        switch (static_cast<ProbeMessageType>(type)) {
            case ProbeMessageType::HEARTBEAT_ACK: { // Heartbeat Ack
                // Repurposed for simple text notifications from backend
                if (m_nextBlockSize > sizeof(quint32)) {
                    QByteArray logData = m_socket->read(m_nextBlockSize - sizeof(quint32));
                    if (!logData.isEmpty()) {
                        emit logMessage(QString::fromUtf8(logData), "SYS");
                    }
                }
                break;
            }
            case ProbeMessageType::PROBE_SUMMARY: { // ProbeSummary
                ProbeSummary summary;
                in >> summary;
                qDebug() << "[ProbeClient] PROBE_SUMMARY pps:" << summary.pps << "bps:" << summary.bitrateKbps;
                emit summaryReceived(summary);
                break;
            }
            case ProbeMessageType::PACKET_INDEX: { // PacketSummary
                PacketSummary pkt;
                in >> pkt.frameNumber >> pkt.timestamp >> pkt.srcIp >> pkt.dstIp 
                   >> pkt.protocol >> pkt.length >> pkt.info;
                // qDebug() << "[ProbeClient] PACKET_INDEX frame:" << pkt.frameNumber << "proto:" << pkt.protocol << "src:" << pkt.srcIp;
                emit packetSummaryReceived(pkt);
                break;
            }
            case ProbeMessageType::PACKET_DETAIL: { // PacketDetail
                uint64_t frameNum;
                QString json;
                in >> frameNum >> json;
                emit packetDetailReceived(frameNum, json);
                break;
            }
            case ProbeMessageType::MEDIA_INFO: { // MediaInfo
                MediaStreamInfo info;
                in >> info.codec >> info.width >> info.height >> info.fps 
                   >> info.profile >> info.level >> info.extra;
                emit mediaInfoReceived(info);
                break;
            }
            default:
                emit logMessage(QString("Unknown message type: %1").arg(type), "WARN");
                // Consume remaining bytes to avoid stream corruption
                if (m_nextBlockSize > sizeof(quint32)) {
                    in.skipRawData(m_nextBlockSize - sizeof(quint32));
                }
                break;
        }

        m_nextBlockSize = 0;
    }
}

void ProbeClient::onError(QAbstractSocket::SocketError socketError)
{
    Q_UNUSED(socketError);
    emit logMessage(QString("Socket error: %1").arg(m_socket->errorString()), "ERROR");
    m_reconnectTimer->start();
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
