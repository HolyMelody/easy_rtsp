#ifndef PROBE_TCP_SERVER_H
#define PROBE_TCP_SERVER_H

#include <QTcpServer>
#include <QTcpSocket>
#include <QObject>
#include <QMap>
#include "common/Protocol.h"

namespace probe {

class CaptureContext;

class ProbeTcpServer : public QTcpServer {
    Q_OBJECT
public:
    explicit ProbeTcpServer(QObject* parent = nullptr);
    ~ProbeTcpServer();

    bool start(uint16_t port);
    void setCaptureContext(CaptureContext* context);

    void sendResponse(QTcpSocket* socket, protocol::MessageType type, const QByteArray& payload);

    // Broadcast realtime data to all connected clients.
    void broadcastSummary(const protocol::ProbeSummary& summary);
    void broadcastPacketIndex(const protocol::PacketIndex& index);

protected:
    void incomingConnection(qintptr socketDescriptor) override;

private slots:
    void onClientDisconnected();
    void onReadyRead();

private:
    void handleMessage(QTcpSocket* socket, const protocol::FrameHeader& header, const QByteArray& payload);

    CaptureContext* m_context = nullptr;
    QList<QTcpSocket*> m_clients;
};

} // namespace probe

#endif // PROBE_TCP_SERVER_H
