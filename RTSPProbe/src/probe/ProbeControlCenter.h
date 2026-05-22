#pragma once

#include <QObject>
#include <QTcpServer>
#include <QTcpSocket>
#include <QVector>
#include <QTimer>
#include <QMap>
#include "common/Protocol.h"
#include "common/Types.h"
#include "TSharkProcess.h"
#include "HtmlReportGenerator.h"

namespace probe {

class CaptureContext;
class ProbeTcpServer;

class ProbeControlCenter : public QObject {
    Q_OBJECT
public:
    explicit ProbeControlCenter(QObject* parent = nullptr);
    ~ProbeControlCenter() override;
    bool startServer(quint16 port = 9999);

    // Data distribution methods
    void broadcastSummary(const protocol::ProbeSummary& summary);
    void broadcastPacketIndex(const protocol::PacketIndex& index,
        const QString& srcIp = QString(), const QString& dstIp = QString(), quint32 length = 0);
    void pushMediaInfo(CaptureContext* ctx, const QByteArray& sps, const QByteArray& pps);

    void analyzeSpsPps(const QByteArray& sps, const QByteArray& pps);

    // Backpressure control
    uint32_t m_packetSkipCounter = 0;
    uint32_t m_skipThreshold = 0; // 0 means no skipping

private slots:
    void onNewConnection();
    void onClientDisconnected();
    void onReadyRead();
    void checkClientHealth();
    void onSummaryTimerTimeout();

private:
    double getCpuUsage();
    uint64_t getMemoryUsage();
    
    void handleMessage(QTcpSocket* client, protocol::MessageType type, const QByteArray& payload);
    void sendFrame(QTcpSocket* client, protocol::MessageType type, const QByteArray& payload);
    void handleInterleavedData(QTcpSocket* client, const QByteArray& data);

    // Synchronous stop() before deleteLater() — required so the TShark thread is torn
    // down before ~CaptureContext runs from the event loop.
    void destroyContextFor(QTcpSocket* client);

    QTcpServer* m_server;
    QVector<QTcpSocket*> m_clients;
    QMap<QTcpSocket*, CaptureContext*> m_clientContexts;
    QMap<QTcpSocket*, QByteArray> m_interleavedBuffers;
    
    QTimer* m_summaryTimer;
    QTimer* m_healthTimer;
    QMap<QTcpSocket*, qint64> m_lastHeartbeat;
    
    // Phase 3 Enhancement
    ProbeTcpServer* m_tcpServer;

    void updateLoadFactor();
    
    // System metrics
    double m_currentCpu = 0.0;
    uint64_t m_currentMem = 0;
    qint64 m_lastCpuTime = 0;
    qint64 m_lastProcessCpuTime = 0;

    void updateHtmlReport(const QMap<QTcpSocket*, protocol::ProbeSummary>& cachedSummaries = {});
};

} // namespace probe
