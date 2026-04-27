#include "ProbeTcpServer.h"
#include "CaptureContext.h"
#include <QDataStream>

namespace probe {

ProbeTcpServer::ProbeTcpServer(QObject* parent) : QTcpServer(parent) {}

ProbeTcpServer::~ProbeTcpServer() {
    for (auto socket : m_clients) {
        socket->disconnectFromHost();
    }
}

bool ProbeTcpServer::start(uint16_t port) {
    if (!listen(QHostAddress::Any, port)) {
        qCritical() << "TCP Server failed to listen on port" << port;
        return false;
    }
    qInfo() << "TCP Server listening on port" << port;
    return true;
}

void ProbeTcpServer::setCaptureContext(CaptureContext* context) {
    m_context = context;
}

void ProbeTcpServer::incomingConnection(qintptr socketDescriptor) {
    QTcpSocket* socket = new QTcpSocket(this);
    if (socket->setSocketDescriptor(socketDescriptor)) {
        connect(socket, &QTcpSocket::readyRead, this, &ProbeTcpServer::onReadyRead);
        connect(socket, &QTcpSocket::disconnected, this, &ProbeTcpServer::onClientDisconnected);
        m_clients.append(socket);
        qInfo() << "New client connected:" << socket->peerAddress().toString();
    } else {
        delete socket;
    }
}

void ProbeTcpServer::onClientDisconnected() {
    QTcpSocket* socket = qobject_cast<QTcpSocket*>(sender());
    if (socket) {
        m_clients.removeAll(socket);
        socket->deleteLater();
        qInfo() << "Client disconnected";
    }
}

void ProbeTcpServer::onReadyRead() {
    QTcpSocket* socket = qobject_cast<QTcpSocket*>(sender());
    if (!socket) return;

    while (socket->bytesAvailable() > 0) {
        if (socket->bytesAvailable() < 4) break;
        
        uint32_t firstWord;
        socket->peek(reinterpret_cast<char*>(&firstWord), 4);
        firstWord = qFromBigEndian(firstWord);

        // 1. Check for Binary Frame
        if (firstWord == protocol::MAGIC_NUM) {
            if (socket->bytesAvailable() < sizeof(protocol::FrameHeader)) break;
            protocol::FrameHeader header;
            socket->peek(reinterpret_cast<char*>(&header), sizeof(protocol::FrameHeader));
            if (socket->bytesAvailable() < header.length) break;
            
            QByteArray buffer = socket->read(header.length);
            QByteArray payload = buffer.mid(sizeof(protocol::FrameHeader));
            handleMessage(socket, header, payload);
            continue;
        }

        // 2. Check for Hub QDataStream
        uint32_t totalSize = firstWord;
        if (socket->bytesAvailable() < totalSize + 4) break;

        socket->read(4);
        QDataStream in(socket);
        in.setVersion(QDataStream::Qt_6_0);
        
        uint32_t type;
        in >> type;
        
        QByteArray payload;
        if (totalSize > 4) {
            payload = socket->read(totalSize - 4);
        }
        
        protocol::FrameHeader virtualHeader;
        virtualHeader.magic = 0;
        virtualHeader.type = type;
        virtualHeader.length = totalSize + 4;
        handleMessage(socket, virtualHeader, payload);
    }
}

void ProbeTcpServer::handleMessage(QTcpSocket* socket, const protocol::FrameHeader& header, const QByteArray& payload) {
    protocol::MessageType type = static_cast<protocol::MessageType>(header.type);

    switch (type) {
        case protocol::MessageType::GET_DETAIL: {
            if (payload.size() >= sizeof(uint64_t)) {
                uint64_t frameId = *reinterpret_cast<const uint64_t*>(payload.constData());
                if (m_context) {
                    QByteArray detail = m_context->getPacketDetail(frameId);
                    sendResponse(socket, protocol::MessageType::PACKET_DETAIL, detail);
                }
            }
            break;
        }
        case protocol::MessageType::HEARTBEAT: {
            sendResponse(socket, protocol::MessageType::HEARTBEAT_ACK, QByteArray());
            break;
        }
        default:
            break;
    }
}

void ProbeTcpServer::sendResponse(QTcpSocket* socket, protocol::MessageType type, const QByteArray& payload) {
    QByteArray block;
    QDataStream out(&block, QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_6_0);

    uint32_t payloadSize = 4 + payload.size();
    out << payloadSize;
    out << static_cast<uint32_t>(type);

    auto sendToSocket = [&](QTcpSocket* s) {
        s->write(block);
        if (!payload.isEmpty()) {
            s->write(payload);
        }
        s->flush();
    };

    if (socket) {
        sendToSocket(socket);
    } else {
        for (auto client : m_clients) {
            sendToSocket(client);
        }
    }
}

void ProbeTcpServer::broadcastSummary(const protocol::ProbeSummary& summary) {
    QByteArray payload(reinterpret_cast<const char*>(&summary), sizeof(protocol::ProbeSummary));
    for (auto socket : m_clients) {
        sendResponse(socket, protocol::MessageType::PROBE_SUMMARY, payload);
    }
}

void ProbeTcpServer::broadcastPacketIndex(const protocol::PacketIndex& index) {
    QByteArray payload(reinterpret_cast<const char*>(&index), sizeof(protocol::PacketIndex));
    for (auto socket : m_clients) {
        sendResponse(socket, protocol::MessageType::PACKET_INDEX, payload);
    }
}

} // namespace probe
