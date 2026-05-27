#pragma once

#include <QString>
#include <QProcess>
#include <QJsonObject>
#include <QJsonArray>
#include <QJsonDocument>
#include <QObject>
#include <QVector>
#include <QMap>
#include <QNetworkInterface>

#include <QThread>

namespace nccs {

struct TSharkPacket {
    int frameNumber;
    double relativeTime;
    QString protocol;
    QString source;
    QString destination;
    QString info;
    quint32 length = 0;
    QJsonObject rawDetails;

    // RTP specific metadata (Phase 3)
    bool hasRtp = false;
    uint32_t rtpSeq = 0;
    uint32_t rtpSsrc = 0;
    uint32_t rtpTimestamp = 0;
    bool isLoss = false;
    bool isDisorder = false;

    // Pre-extracted fields to avoid carrying rawDetails through the pipeline
    QString rtpPayloadHex;  // RTP payload as hex string (extracted in parser)
};

class TSharkParserWorker;
class TSharkBatchDispatcher;

class TSharkProcess : public QObject {
    Q_OBJECT

public:
    explicit TSharkProcess(QObject* parent = nullptr);
    ~TSharkProcess();
    
    // Set custom tshark path (from EnvironmentChecker)
    void setTSharkPath(const QString& path);
    
    // Run tshark on a pcap file to get JSON output
    bool analyzePcap(const QString& filePath, const QString& filter = "");
    
    // Live capture (Phase 3 Enhancement)
    bool startLiveCapture(const QString& interfaceName, const QString& filter = "", const QString& savePath = "");
    void stopCapture();
    bool isRunning() const;

    // Buffer management (Phase 4)
    void setBufferSize(int mb); // Set tshark capture buffer size
    void setRingBufferSize(int count); // Set internal ring buffer size

    // Packet detail (Phase 3)
    QString getPacketDetail(int frameNumber);
    QString m_lastPcapPath;

    void setBatchInterval(int ms);

    // Auto-detect the capture interface for a given target host IP
    // Returns tshark interface index (e.g. "5") or empty if not found
    // Must be called after setTSharkPath()
    QString detectInterfaceForHost(const QString& hostIp);

    // Cache tshark -D output for interface lookup
    void cacheInterfaceList();
    QStringList getInterfaceList() const { return m_interfaceList; }
    QMap<QString, QString> m_ifaceMacToIndex; // MAC (lower, no colons) -> tshark index

signals:
    void dataReceivedForWorker(const QByteArray& data);
    void resetWorker();

    void packetReceived(const TSharkPacket& packet);
    void packetsReceivedBatch(const QVector<TSharkPacket>& packets);
    void analysisFinished(const QVector<TSharkPacket>& packets);
    void errorOccurred(const QString& error);
    void progressUpdated(int percentage);

private slots:
    void onProcessFinished(int exitCode, QProcess::ExitStatus exitStatus);
    void onReadyReadStandardOutput();
    void onReadyReadStandardError();

private:
    QString m_tsharkPath;
    QProcess* m_process;
    TSharkBatchDispatcher* m_batchDispatcher;
    QByteArray m_outputBuffer;
    bool m_isLiveCapture = false;
    bool m_userStopped = false;
    QByteArray m_liveLineBuffer;
    
    TSharkPacket parseSingleJsonObj(const QJsonObject& obj);
    QVector<TSharkPacket> parseJsonArray(const QByteArray& data);

    QStringList m_interfaceList;

    TSharkParserWorker* m_worker;
    QThread* m_workerThread;
    
    int m_tsharkBufferSize = 2; // Default 2MB for tshark internal buffer (-B)
    int m_maxPendingPackets = 5000;
};

} // namespace nccs
