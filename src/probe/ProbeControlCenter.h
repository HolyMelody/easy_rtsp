#pragma once

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QVector>
#include <QTimer>
#include "common/Protocol.h"
#include "TSharkProcess.h"

namespace probe {

class ProbeControlCenter : public QObject {
    Q_OBJECT
public:
    explicit ProbeControlCenter(QObject* parent = nullptr);
    ~ProbeControlCenter() override;
    bool startServer(quint16 port = 9999);

    // Data distribution methods
    void broadcastSummary(const protocol::ProbeSummary& summary);
    void broadcastPacketIndex(const protocol::PacketIndex& index);

private slots:
    void onNewConnection();
    void onClientDisconnected();
    void onReadyRead();
    void onTSharkPacketReceived(const nccs::TSharkPacket& packet);

private:
    void handleMessage(QTcpSocket* client, protocol::MessageType type, const QByteArray& payload);
    void sendFrame(QTcpSocket* client, protocol::MessageType type, const QByteArray& payload);

    QTcpServer* m_server;
    QVector<QTcpSocket*> m_clients;
    nccs::TSharkProcess* m_tshark;
    
    // Stats for summary
    uint64_t m_packetCount = 0;
    uint64_t m_byteCount = 0;
    class QTimer* m_summaryTimer;
    
    // HTML Report Cache
    QVector<nccs::TSharkPacket> m_recentPackets;
    void updateHtmlReport(const protocol::ProbeSummary& summary);
};

} // namespace probe
