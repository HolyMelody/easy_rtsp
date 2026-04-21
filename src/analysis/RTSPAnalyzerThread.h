#pragma once

#include <QThread>
#include <QMutex>
#include <QWaitCondition>
#include <QString>
#include <QByteArray>
#include <memory>
#include <atomic>

#include "analysis/RTSPDataModels.h"

// Forward declarations for FFmpeg types
struct AVFormatContext;
struct AVIOContext;

namespace nccs {

class RTSPAnalyzerThread : public QThread
{
    Q_OBJECT

public:
    explicit RTSPAnalyzerThread(QObject* parent = nullptr);
    ~RTSPAnalyzerThread() override;

    // Start analysis with given URL
    void startAnalysis(const QString& url);
    
    // Stop analysis
    void stopAnalysis();
    
    // Get current session info
    RTSPSession getSessionInfo() const;
    
    // Get current signaling records
    QVector<SignalingRecord> getSignalingRecords() const;
    
    // Get SDP info
    SDPInfo getSDPInfo() const;
    
    // Get RTP stats
    RTPStats getRTPStats() const;
    
    // Get anomalies
    QVector<Anomaly> getAnomalies() const;

signals:
    // Analysis started
    void analysisStarted();
    
    // Analysis stopped
    void analysisStopped();
    
    // Error occurred
    void errorOccurred(const QString& error);
    
    // New signaling record captured
    void signalingRecordCaptured(const SignalingRecord& record);
    
    // SDP parsed
    void sdpParsed(const SDPInfo& sdpInfo);
    
    // RTP stats updated
    void rtpStatsUpdated(const RTPStats& stats);
    
    // Anomaly detected
    void anomalyDetected(const Anomaly& anomaly);
    
    // Connection status changed
    void connectionStatusChanged(const QString& status);

protected:
    void run() override;

private:
    // FFmpeg AVIO callback functions
    static int avioReadCallback(void* opaque, uint8_t* buf, int buf_size);
    static int avioWriteCallback(void* opaque, uint8_t* buf, int buf_size);
    static int64_t avioSeekCallback(void* opaque, int64_t offset, int whence);
    
    // Internal processing
    bool openFFmpegContext(const QString& url);
    void closeFFmpegContext();
    void processRTSPData(const QByteArray& data, bool isRequest);
    void processRTPPacket(const uint8_t* data, int size);
    void processRTCPPacket(const uint8_t* data, int size);
    void updateRTPStats(const uint8_t* rtpHeader, int size);
    
    // FFmpeg log callback for RTSP signaling interception
    static void ffmpegLogCallback(void* ptr, int level, const char* fmt, va_list vl);
    void setupFFmpegLogCallback();
    
    // RTSP message reassembly
    void reassembleRTSPMessage(const QByteArray& data);
    void processCompleteMessage(const QByteArray& message);
    
    // SDP parsing
    SDPInfo parseSDP(const QByteArray& sdpData);
    
    // Extract real signaling/SDP from FFmpeg context after connection
    void extractSignalingFromContext();
    QString reconstructSDPFromContext();
    
    // Anomaly detection
    void checkForAnomalies();
    
    // State management
    void setSessionState(RTSPSessionState state);

private:
    // Thread control
    std::atomic<bool> m_running;
    std::atomic<bool> m_starting;
    std::atomic<bool> m_stopRequested;
    mutable QMutex m_mutex;
    QWaitCondition m_waitCondition;
    
    // FFmpeg context
    AVFormatContext* m_formatContext;
    AVIOContext* m_customAvio;
    
    // RTSP session
    RTSPSession m_session;
    
    // Data storage
    QVector<SignalingRecord> m_signalingRecords;
    SDPInfo m_sdpInfo;
    RTPStats m_rtpStats;
    QVector<Anomaly> m_anomalies;
    
    // Message reassembly buffer
    QByteArray m_reassemblyBuffer;
    
    // Timing
    qint64 m_sessionStartTimeMs;
    
    // RTCP state
    uint32_t m_lastRTCPNTPSeconds;
    uint32_t m_lastRTCPNTPFraction;
    bool m_hasReceivedRTCP;
    
    // FFmpeg log interception
    QByteArray m_logBuffer;
    
    // Configuration
    static const int MAX_SIGNaling_RECORDS = 1000;
    static const int REASSEMBLY_BUFFER_SIZE = 65536;
};

} // namespace nccs
