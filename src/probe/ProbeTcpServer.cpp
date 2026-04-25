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

    while (socket->bytesAvailable() >= sizeof(protocol::FrameHeader)) {
        // 预览 Header
        protocol::FrameHeader header;
        if (socket->peek(reinterpret_cast<char*>(&header), sizeof(protocol::FrameHeader)) != sizeof(protocol::FrameHeader)) {
            break;
        }

        if (header.magic != protocol::MAGIC_NUM) {
            socket->read(1); // 错位搜索
            continue;
        }

        if (socket->bytesAvailable() < header.length) {
            break; // 数据包不完整
        }

        // 读取完整包
        QByteArray buffer = socket->read(header.length);
        QByteArray payload = buffer.mid(sizeof(protocol::FrameHeader));
        handleMessage(socket, header, payload);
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
    protocol::FrameHeader header;
    header.magic = protocol::MAGIC_NUM;
    header.type = static_cast<uint32_t>(type);
    header.length = sizeof(protocol::FrameHeader) + payload.size();

    if (socket) {
        socket->write(reinterpret_cast<const char*>(&header), sizeof(protocol::FrameHeader));
        if (!payload.isEmpty()) {
            socket->write(payload);
        }
        socket->flush();
    } else {
        // 广播给所有客户端
        for (auto client : m_clients) {
            client->write(reinterpret_cast<const char*>(&header), sizeof(protocol::FrameHeader));
            if (!payload.isEmpty()) {
                client->write(payload);
            }
            client->flush();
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
