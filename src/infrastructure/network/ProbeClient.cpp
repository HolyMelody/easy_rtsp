#include "ProbeClient.h"
#include <QDataStream>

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
    emit logMessage(QString("Connecting to probe at %1:%2...").arg(host).arg(port), "DEBUG");
    m_socket->connectToHost(host, port);
}

void ProbeClient::disconnectFromProbe()
{
    m_socket->disconnectFromHost();
    m_heartbeatTimer->stop();
    m_reconnectTimer->stop();
}

bool ProbeClient::isConnected() const
{
    return m_socket->state() == QAbstractSocket::ConnectedState;
}

void ProbeClient::sendStartCapture(const QString& url)
{
    if (!isConnected()) return;

    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);

    // Header placeholder
    out << (quint32)0 << (quint32)1; // Type 1: Start Capture
    out << url;

    // Update size
    out.device()->seek(0);
    out << (quint32)(block.size() - sizeof(quint32));

    m_socket->write(block);
    emit logMessage(QString("Sent START_CAPTURE for %1").arg(url), "CMD");
}

void ProbeClient::sendStopCapture()
{
    if (!isConnected()) return;

    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);

    out << (quint32)sizeof(quint32) << (quint32)2; // Type 2: Stop Capture
    m_socket->write(block);
    emit logMessage("Sent STOP_CAPTURE", "CMD");
}

void ProbeClient::requestPacketDetail(uint64_t frameNumber)
{
    if (!isConnected()) return;

    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);

    out << (quint32)0 << (quint32)3; // Type 3: Get Detail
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
}

void ProbeClient::onReadyRead()
{
    static quint32 nextBlockSize = 0;
    QDataStream in(m_socket);
    in.setVersion(QDataStream::Qt_6_0);

    while (m_socket->bytesAvailable() > 0) {
        if (nextBlockSize == 0) {
            if (m_socket->bytesAvailable() < sizeof(quint32)) return;
            in >> nextBlockSize;
        }

        if (m_socket->bytesAvailable() < nextBlockSize) return;

        quint32 type;
        in >> type;

        switch (type) {
            case 100: { // ProbeSummary
                ProbeSummary summary;
                in >> summary.timestampMs >> summary.pps >> summary.bitrateKbps 
                   >> summary.packetLossRate >> summary.jitterMs >> summary.protocolDistribution;
                emit summaryReceived(summary);
                break;
            }
            case 101: { // PacketSummary
                PacketSummary pkt;
                in >> pkt.frameNumber >> pkt.timestamp >> pkt.srcIp >> pkt.dstIp 
                   >> pkt.protocol >> pkt.length >> pkt.info;
                emit packetSummaryReceived(pkt);
                break;
            }
            case 102: { // PacketDetail
                uint64_t frameNum;
                QString json;
                in >> frameNum >> json;
                emit packetDetailReceived(frameNum, json);
                break;
            }
            case 999: { // Heartbeat Ack
                // emit logMessage("Heartbeat ACK received", "DEBUG");
                break;
            }
        }

        nextBlockSize = 0;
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

    out << (quint32)sizeof(quint32) << (quint32)0; // Type 0: Heartbeat
    m_socket->write(block);
}

} // namespace nccs
