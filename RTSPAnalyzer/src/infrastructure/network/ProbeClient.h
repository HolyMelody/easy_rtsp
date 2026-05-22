#pragma once

#include <QObject>
#include <QTcpSocket>
#include <QTimer>
#include <QQueue>
#include <QProcess>
#include "common/Types.h"
#include "analysis/RTSPDataModels.h"

namespace nccs {

/**
 * @brief ProbeClient handles the connection to the external RTSP-Expert-Probe process.
 * It implements a robust asynchronous communication link.
 */
class ProbeClient : public QObject {
    Q_OBJECT

public:
    explicit ProbeClient(QObject* parent = nullptr);
    ~ProbeClient();

    void connectToProbe(const QString& host = "127.0.0.1", quint16 port = 9999);
    void sendSubscribeDiagnosis();
    void disconnectFromProbe();
    bool isConnected() const;
    bool isConnecting() const;

    // Outbound commands
    void sendStartCapture(const QString& url, const QString& interfaceName = "");
    void sendStopCapture();
    void sendResetCapture(); // 鍙戦€佸己鍒堕噸缃寚浠?
    void requestPacketDetail(uint64_t frameNumber);

signals:
    void connectionStatusChanged(bool connected);
    void summaryReceived(const nccs::ProbeSummary& summary);
    void packetSummaryReceived(const nccs::PacketSummary& pktSummary);
    void packetDetailReceived(uint64_t frameNumber, const QString& json);
    void mediaInfoReceived(const nccs::MediaStreamInfo& mediaInfo);
    void logMessage(const QString& msg, const QString& type = "INFO");

private slots:
    void onConnected();
    void onDisconnected();
    void onReadyRead();
    void onError(QAbstractSocket::SocketError socketError);
    void sendHeartbeat();
    void onProbeProcessError(QProcess::ProcessError error);
    void onProbeProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);

private:
    void processIncomingData();
    void processMessage(ProbeMessageType type, const QByteArray& payload);
    
    QTcpSocket* m_socket;
    QTimer* m_heartbeatTimer;
    QTimer* m_reconnectTimer;
    QString m_host;
    quint16 m_port;
    int m_reconnectAttempts = 0;
    bool m_probeBinaryMissing = false;

    quint32 m_nextBlockSize = 0;
    QProcess* m_probeProcess;
    bool m_shuttingDown = false;
};

} // namespace nccs
