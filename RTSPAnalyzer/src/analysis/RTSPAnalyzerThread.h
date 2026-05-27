#pragma once

#include <QThread>
#include <QMutex>
#include <QWaitCondition>
#include <QString>
#include <QByteArray>
#include <memory>
#include <atomic>

#include "analysis/RTSPDataModels.h"
#include "analysis/AudioVideoSyncAnalyzer.h"

// Forward declarations for FFmpeg types
struct AVFormatContext;
struct AVIOContext;

#include "analysis/NALUParser.h"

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
    
    // Get current anomalies
    QVector<Anomaly> getAnomalies() const;

    // Get stream metadata
    StreamMetadata getStreamMetadata() const;

    // Get NALU records (Phase 1)
    QVector<NALUInfo> getNaluRecords() const;

    // Get GOP metrics (Phase 2)
    GOPMetrics getGopMetrics() const;

    // Get audio-video sync analyzer (Phase 3)
    AudioVideoSyncAnalyzer* getAudioVideoSyncAnalyzer() const { return m_audioVideoSync.get(); }

    // Update SDP info from external source (e.g., player format context)
    void updateSDPInfo(const SDPInfo& sdpInfo);

    // Called by video player to report frame data for QoS estimation
    void recordFrameData(int size, qint64 pts = -1, bool isAudio = false, bool isKeyFrame = false, int pictType = 0, uint16_t rtpSeq = 0, bool hasRtpSeq = false, int audioClockRateHz = 0);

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

    // NALU detected (Phase 1)
    void naluCaptured(const NALUInfo& info);
    
    // Metadata (Phase 1)
    void metadataReady(int channelId, const nccs::StreamMetadata& metadata);

    // GOP Metrics (Phase 2)
    void gopMetricsUpdated(const nccs::GOPMetrics& metrics);

    // Audio-Video Sync Metrics Updated (Phase 3)
    void audioVideoSyncUpdated(const nccs::AudioVideoSyncMetrics& metrics);

    // Connection status changed
    void connectionStatusChanged(const QString& status);

    // [NEW] RTP Port Discovered (Phase 4.1)
    void rtpPortDiscovered(int port);

    // Shadow Packet Received (with RTP diagnostics)
    void shadowPacketReceived(const nccs::PacketSummary& packet);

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
    void updateAppLossStats();

    // FFmpeg log callback for RTSP signaling interception
    static void ffmpegLogCallback(void* ptr, int level, const char* fmt, va_list vl);
    void setupFFmpegLogCallback();

    // Drain queued FFmpeg RTSP TRACE logs and convert to signaling records
    void drainFfmpegRtspLogs();
    
    // RTSP message reassembly
    void reassembleRTSPMessage(const QByteArray& data);
    void processCompleteMessage(const QByteArray& message, qint64 enqueueTimeMs = 0);

    // FFmpeg TRACE log direction tracking
    // 0 = unknown, 1 = C->S (Sending), 2 = S->C (Received)
    std::atomic<int> m_ffmpegLogDirection{0};

    // FFmpeg log interception (keep callback lightweight)
    mutable QMutex m_ffmpegLogMutex;
    QVector<QPair<qint64, QByteArray>> m_ffmpegLogQueue;  // (enqueue timestamp ms, log data)
    
    // SDP parsing
    SDPInfo parseSDP(const QByteArray& sdpData);
    
    // Anomaly detection
    void checkForAnomalies();
    
    // State management
    void setSessionState(RTSPSessionState state);

    // Metadata tracking
    void metadataUpdated(const nccs::StreamMetadata& metadata);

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
    
    // Session data
    RTSPSession m_session;
    StreamMetadata m_metadata;
    RTPStats m_rtpStats;
    GOPMetrics m_gopMetrics;
    
    // Data storage
    QVector<SignalingRecord> m_signalingRecords;
    SDPInfo m_sdpInfo;
    QVector<Anomaly> m_anomalies;
    
    // Message reassembly buffer
    QByteArray m_reassemblyBuffer;
    
    // Timing
    qint64 m_sessionStartTimeMs;
    
    // NALU Analysis (Phase 1)
    NALUParser m_naluParser;
    QVector<NALUInfo> m_naluRecords;
    QString m_videoCodec; // from SDP

    // Audio-Video Sync Analysis (Phase 3)
    std::unique_ptr<AudioVideoSyncAnalyzer> m_audioVideoSync;
    int m_audioClockRateHz{48000};
    int m_audioFrameCounter{0};

    // [NEW] Compliance tracking state
    bool m_hasSeenSps{false};
    bool m_hasSeenPps{false};
    bool m_hasSeenVps{false};
    qint64 m_lastValidPts{-1};

    // [FIX] Former static locals 鈫?member vars, reset on new session
    qint64 m_lastTimingPts{-1};
    double m_ptsJitterAvgInterval{0.0};
    double m_ptsJitterM2{0.0};
    int m_ptsJitterCount{0};
    qint64 m_lastArrivalTime{0};
    double m_avgArrivalInterval{33.3};
    bool m_arrivalIntervalValid{false};
    int m_arrivalFrameCount{0};
    uint32_t m_lastLostPackets{0};

    // Shadow Signal Upgrade: FU-A state tracking & frame diagnostics
    uint64_t m_videoFrameCounter{0};     // Monotonic video frame number
    uint64_t m_currentGopIndex{0};       // Sequential GOP index for the active span
    bool m_fuInProgress{false};          // Currently in FU-A fragmentation
    NALUType m_fuCurrentType{NALUType::Unknown}; // Type of current FU-A
    bool m_currentFrameHadStart{false};  // Current logical frame had FU-A Start
    bool m_currentFrameHadEnd{false};    // Current logical frame had FU-A End

    // RTCP state
    uint32_t m_lastRTCPNTPSeconds;
    uint32_t m_lastRTCPNTPFraction;
    bool m_hasReceivedRTCP;
    
    // FFmpeg log interception
    QByteArray m_logBuffer;
    std::atomic<bool> m_ffmpegDecodeError{false}; // Set by FFmpeg log callback on decode error
    bool m_waitingForSdpBody = false;  // true after DESCRIBE response headers, waiting for SDP: log entry
    bool m_inRtspMessage = false;      // true while accumulating RTSP message lines
    QByteArray m_currentRtspMessage;   // reassembly buffer for current RTSP message

    // CSeq-based latency tracking: CSeq -> request timestamp (ms)
    QMap<int, qint64> m_cseqTimestamps;
    
    // Configuration
    static const int MAX_SIGNaling_RECORDS = 1000;
    static const int REASSEMBLY_BUFFER_SIZE = 65536;
};

} // namespace nccs
