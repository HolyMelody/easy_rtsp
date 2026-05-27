#pragma once

#include <QString>
#include <QDateTime>
#include <QMap>
#include <QVector>
#include <QByteArray>
#include <QMetaType>
#include "common/Types.h"

namespace nccs {

// Stream Metadata (Phase 1)
struct StreamMetadata {
    QString codec;              // "H264", "H265"
    int width = 0;
    int height = 0;
    QString profile;            // e.g., "High", "Main"
    int level = 0;              // e.g., 41 (for 4.1)
    QString pixelFormat;        // e.g., "yuv420p"
    double fps = 0.0;
    QByteArray extradata;       // Raw SPS/PPS/VPS
    QMap<QString, QString> extra; // Additional parameters (e.g., max_num_ref_frames)
    qint64 lastUpdateMs = 0;
};

// RTSP Session State
enum class RTSPSessionState {
    Idle,
    Connecting,
    Active,
    Error
};

// RTSP Session Context
struct RTSPSession {
    QString url;
    QString sessionId;
    int cSeq = 0;
    QString authMethod;                    // "None" / "Basic" / "Digest"
    QDateTime connectTime;
    QDateTime disconnectTime;
    RTSPSessionState state = RTSPSessionState::Idle;
    
    // Keep-alive status (Phase 0)
    qint64 lastKeepAliveRequestMs = 0;
    qint64 lastKeepAliveResponseMs = 0;
    bool heartbeatLost = false;
};

// Single Signaling Interaction Record
struct SignalingRecord {
    qint64 timestampMs;                    // Relative to session start (ms)
    QString direction;                     // "C->S" / "S->C"
    QString method;                         // OPTIONS / DESCRIBE / SETUP / PLAY / ...
    int statusCode = 0;                     // Response status code (0 = request)
    QString statusText;                     // Response status text (e.g. "OK", "Not Found")
    QMap<QString, QString> headers;
    QByteArray rawBody;                     // SDP / response body
    qint64 latencyMs = 0;                  // Request to response latency
};

// SDP Media Description
struct SDPMediaDesc {
    QString mediaType;                     // "video" / "audio"
    int port = 0;                         // Media port (0 = RTSP controlled)
    QString transport;                     // "RTP/AVP" / "RTP/AVP/TCP" etc.
    int payloadType = 0;
    QString codec;                         // "H264" / "H265" / "PCMU"
    int clockRate = 0;
    QString profileLevelId;
    QString spropParameterSets;            // SPS/PPS base64
    QString controlUrl;                    // a=control URL
    QMap<QString, QString> attributes;
};

// SDP Parse Result
struct SDPInfo {
    QString version;
    QString origin;
    QString sessionName;
    QString sessionInfo;
    QString connectionAddr;
    qint64 sessionStartTime = 0;
    qint64 sessionStopTime = 0;
    QVector<SDPMediaDesc> mediaStreams;
    QMap<QString, QString> attributes;
    QStringList rawLines;
    QString translatedDescription;  // SDP 
    bool hasWarnings = false;
    QStringList warnings;
};

// RTP Statistics
struct RTPStats {
    quint32 expectedSeqNum = 0;
    quint32 lastSeqNum = 0;
    bool hasLastSeq = false; // Sprint 3
    quint64 totalPackets = 0;
    quint64 lostPackets = 0;         // Network layer (RTP Seq)
    quint64 appLostFrames = 0;      // Application layer (FPS deficit)
    quint64 appTotalFramesExpected = 0; 
    quint64 disorderedPackets = 0;
    quint64 totalBytes = 0;  // Total bytes received for bitrate calculation
    double jitterMs = 0.0;
    double bitrateKbps = 0.0;
    quint32 lastRTPTimestamp = 0;
    qint64 lastNTPTimestampMs = 0;
    double rttMs = 0.0;
    quint32 iFrameInterval = 0;

    // A/V Sync (Phase 0)
    qint64 lastAudioPTS = -1;
    qint64 lastVideoPTS = -1;
    double avSyncOffsetMs = 0.0;

    // VLC-style FFmpeg-level statistics (from RTSPPlayerController)
    quint64 demuxedPackets = 0;   // Packets read by av_read_frame
    quint64 decodedFrames = 0;    // Frames decoded by avcodec_receive_frame
    quint64 demuxLostPackets = 0; // Packets lost at demux level (read errors)
    quint64 corruptPackets = 0;   // Corrupt/undecodable packets

    // Detailed RTP info (Sprint 3)
    QMap<QString, QString> extensionHeaders; // e.g., "Transport-Wide CC"
};

// Confidence Level for Metrics
enum class ConfidenceLevel {
    LevelA,  // Strict RFC
    LevelB,  // Approximation
    LevelC   // Unavailable
};

// Anomaly Detection Rule Result
struct Anomaly {
    QString id;
    QString severity;                      // "warning" / "error"
    QString category;                      // "network" / "protocol" / "sdp"
    QString description;
    QString suggestion;
    QString rfcReference;
    qint64 timestampMs;
};

// Compliance Score
struct ComplianceScore {
    double rfcCompliance = 0.0;            // RFC 2326 compliance (0-100)
    double sdpStandard = 0.0;              // SDP standard (0-100)
    double rtpCompliance = 0.0;            // RTP compliance (0-100)
    double timingCorrectness = 0.0;        // Timing correctness (0-100)
    double errorHandling = 0.0;            // Error handling (0-100)
    double overallScore = 0.0;              // Weighted overall (0-100)
    
    QMap<QString, ConfidenceLevel> confidenceLevels;
    QMap<QString, QString> deductionDetails;
};

// Transport Health Score
struct TransportHealthScore {
    double smoothnessIndex = 0.0;          // Smoothness (0-100)
    double packetLossRate = 0.0;           // Packet loss rate (%)
    double jitterMs = 0.0;                 // Jitter (ms)
    double rttMs = 0.0;                    // RTT (ms)
    double overallScore = 0.0;             // Overall health (0-100)
    double bitrateKbps = 0.0;              // [NEW] Bitrate (kbps)
    uint64_t lostPackets = 0;              // [NEW] Total lost packets
    
    ConfidenceLevel confidence = ConfidenceLevel::LevelA;
};

// Device Capability Profile
enum class DeviceBehavior {
    RequiresUserAgent,
    ShortSessionTimeout,       // < 60s
    AVPFNotSupported,
    NoOptionsSupport,          // OPTIONS returns 405
    NonStandardInterleaved    // Interleaved channels not 0-1
};

struct DeviceProfile {
    QString manufacturer;
    QString model;
    QString firmwareVersion;
    QVector<DeviceBehavior> specialBehaviors;
    QMap<QString, QString> customHeaders;
};

// Parameter Set transmission modes
enum class ParameterSetMode {
    Unknown,
    InBand,       // Parameters (SPS/PPS) sent within RTP stream
    OutOfBand,    // Parameters sent only in SDP (sprop-parameter-sets)
    Hybrid        // Parameters sent in both
};

// Video content health score
struct CodecScore {
    double gopStability = 0.0;
    double iFrameRatioScore = 0.0;
    double naluCompliance = 0.0;
    double timingSmoothness = 0.0;
    double overallScore = 0.0;

    // Detailed stats for tooltips/reports
    double avgGopSize = 0.0;
    double iToPRatio = 0.0;
    int missingSpsPpsCount = 0;
    ParameterSetMode transmissionMode = ParameterSetMode::Unknown;
    bool hasSdpParameters = false;
};

// Audio stream health score
struct AudioScore {
    double streamIntegrity = 0.0;      // Packet/runtime continuity (0-100)
    double syncAlignment = 0.0;        // A/V sync quality (0-100)
    double continuity = 0.0;           // Silence/backpressure continuity (0-100)
    double overallScore = 0.0;         // Overall audio health (0-100)

    double packetLossRate = 0.0;       // Loss rate (%)
    double jitterMs = 0.0;             // Audio jitter (ms)
    qint64 delayMs = 0;                // Current A/V delay (ms)
    quint64 decodedFrames = 0;         // Frames observed at audio callback boundary
    quint64 droppedBytes = 0;          // Bytes dropped by the audio sink backlog
    quint64 backpressureEvents = 0;    // Sink/backlog backpressure events
    bool hasAudioTrack = false;
    bool hasRuntimeMetrics = false;
};

// GOP Stability Metrics (Phase 2)
struct GOPMetrics {
    int gopFrameCount = 0;       // Total frames in the last completed GOP
    double gopDurationMs = 0.0;  // Duration of the last completed GOP in ms
    double avgGopLengthMs = 0.0; // Moving average of GOP duration
    double lastGopDurationMs = 0.0; // Duration of the last completed GOP
    int lastGopFrameCount = 0;   // Frame count of the last completed GOP
    double gopStability = 100.0; // Stability score (0-100)
    int iFrameCount = 0;         // Total I-frames received
    qint64 lastIFrameTime = 0;   // Timestamp of the last I-frame
    QString anomalyType;         // "None", "GOP_JUMP", "UNEXPECTED_B", "LONG_GOP"
    
    // Timing Metrics (Phase 2 Enhancement)
    double ptsJitterMs = 0.0;     // Standard deviation of PTS intervals
    double timingScore = 100.0;   // Timing smoothness score (0-100)
};

// Summary data received from future RTSP-Expert-Probe (Phase 4 linkage hook)
struct ProbeSummary {
    qint64 timestampMs;
    double pps;                // Packets Per Second
    double bitrateKbps;        // Bitrate in Kbps
    double packetLossRate;     // %
    double jitterMs;
    QMap<QString, double> protocolDistribution; // "RTP", "RTCP", "RTSP", "Other"
    
    // Anomaly flags
    bool hasSignalingError = false;
    bool hasHighLatency = false;

    // Phase 4: Virtual Buffer metrics (Synced with Backend)
    double bufferWatermark = 0.0;    // 0.0 - 1.0
    uint32_t bufferOverflows = 0;
    uint32_t bufferUnderflows = 0;
};

// DataStream operators for Probe communication
inline QDataStream& operator<<(QDataStream& out, const ProbeSummary& s) {
    out << s.timestampMs << s.pps << s.bitrateKbps << s.packetLossRate << s.jitterMs << s.protocolDistribution << s.hasSignalingError << s.hasHighLatency << s.bufferWatermark << s.bufferOverflows << s.bufferUnderflows;
    return out;
}
inline QDataStream& operator>>(QDataStream& in, ProbeSummary& s) {
    in >> s.timestampMs >> s.pps >> s.bitrateKbps >> s.packetLossRate >> s.jitterMs >> s.protocolDistribution >> s.hasSignalingError >> s.hasHighLatency >> s.bufferWatermark >> s.bufferOverflows >> s.bufferUnderflows;
    return in;
}
// Lightweight packet summary for virtualization (Phase 4)
struct PacketSummary {
    uint64_t frameNumber = 0;
    double timestamp = 0.0;
    QString srcIp;
    QString dstIp;
    QString protocol;
    uint32_t length = 0;
    QString info;
    
    // Status bits (Sprint 4: Data Awareness)
    // 0: Normal, 1: Loss, 2: Disorder, 3: Duplicate
    uint8_t status = 0; 
    uint16_t rtpSeq = 0;
    uint64_t videoFrameNo = 0; // For GOP mapping

    // --- Shadow Signal Upgrade: RTP Layer Diagnostics ---
    bool     hasSeqGap = false;    // RTP seq gap detected (packet loss)
    uint16_t lossCount = 0;       // Number of lost packets in gap

    // --- [鏂板] NALU/甯у畬鏁存€?---
    uint8_t  naluType = 0;         // 1=P, 5=IDR, 7=SPS, 8=PPS
    bool     isKeyframe = false;   // 鏄惁鍏抽敭甯?
    bool     fuStart = false;      // FU-A 寮€濮嬩綅
    bool     fuEnd = false;        // FU-A 缁撴潫浣?
    bool     isComplete = true;    // 閫昏緫鍒ゅ畾锛歋...E 鏄惁榻愬叏

    // --- [鏂板] 淇′护杩囨护鏍囪 ---
    bool     isKeepAlive = false;  // 鏄惁淇濇椿淇′护 (GET_PARAMETER/OPTIONS with no body)

    // --- [鏂板] 鍋ュ悍鐘舵€佽瘎浠?---
    enum Health { HEALTHY, DAMAGED, CRITICAL };
    Health   healthStatus = HEALTHY;

    // --- [鏂板] 鐪熷€兼潵婧?(鐢ㄤ簬鍗曡皟鍗囩骇/閬垮厤鍥為€€) ---
    enum TruthSource { NONE = 0, SHADOW = 1, TSHARK = 2, PROBE = 3 };
    TruthSource truthSource = NONE;
};

// GOP-level summary used by the GOP overview widget and AI context.
struct GopSummaryItem {
    uint64_t gopIndex = 0;
    uint64_t representativeFrameNo = 0;
    qint64 startTimestampMs = 0;
    qint64 durationMs = 0;
    int frameCount = 0;
    int idrCount = 0;
    int pCount = 0;
    int bCount = 0;
    int spsCount = 0;
    int ppsCount = 0;
    int vpsCount = 0;
    int seiCount = 0;
    int invalidCount = 0;
    int lossCount = 0;
    PacketSummary::Health health = PacketSummary::HEALTHY;
    QString anomalyType; // Optional GOP-level anomaly tag.
};

struct NaluSummary {
    int totalCount = 0;
    int idrCount = 0;
    int pCount = 0;
    int bCount = 0;
    int spsCount = 0;
    int ppsCount = 0;
    int vpsCount = 0;
    int seiCount = 0;
    int invalidCount = 0;
    qint64 maxIdrIntervalMs = 0;
    qint64 sumIdrIntervalMs = 0;
    int idrIntervalCount = 0;

    double avgIdrIntervalMs() const {
        return idrIntervalCount > 0 ? sumIdrIntervalMs / double(idrIntervalCount) : 0.0;
    }
};

struct RtpStreamSummary {
    int sampleCount = 0;
    quint64 latestTotalPackets = 0;
    quint64 latestLostPackets = 0;
    double latestJitterMs = 0.0;
    double latestBitrateKbps = 0.0;
    double latestRttMs = 0.0;
};

struct RtpStreamInfo {
    QString streamId;
    QString ssrc;
    int payloadType = -1;
    QString codec;
    int clockRate = 0;
    QString srcEndpoint;
    QString dstEndpoint;
    quint64 packetCount = 0;
    int firstSeq = -1;
    int lastSeq = -1;
    quint64 firstTimestamp = 0;
    quint64 lastTimestamp = 0;
    quint64 lossCount = 0;
    double lossRatio = 0.0;
    double jitterMs = 0.0;
    double bitrateKbps = 0.0;
    qint64 firstSeenMs = 0;
    qint64 lastSeenMs = 0;
    bool hasJitter = false;
    bool hasBitrate = false;
};

inline bool operator==(const RtpStreamInfo& lhs, const RtpStreamInfo& rhs)
{
    return lhs.streamId == rhs.streamId
        && lhs.ssrc == rhs.ssrc
        && lhs.payloadType == rhs.payloadType
        && lhs.codec == rhs.codec
        && lhs.clockRate == rhs.clockRate
        && lhs.srcEndpoint == rhs.srcEndpoint
        && lhs.dstEndpoint == rhs.dstEndpoint
        && lhs.packetCount == rhs.packetCount
        && lhs.firstSeq == rhs.firstSeq
        && lhs.lastSeq == rhs.lastSeq
        && lhs.firstTimestamp == rhs.firstTimestamp
        && lhs.lastTimestamp == rhs.lastTimestamp
        && lhs.lossCount == rhs.lossCount
        && qFuzzyCompare(lhs.lossRatio + 1.0, rhs.lossRatio + 1.0)
        && qFuzzyCompare(lhs.jitterMs + 1.0, rhs.jitterMs + 1.0)
        && qFuzzyCompare(lhs.bitrateKbps + 1.0, rhs.bitrateKbps + 1.0)
        && lhs.firstSeenMs == rhs.firstSeenMs
        && lhs.lastSeenMs == rhs.lastSeenMs
        && lhs.hasJitter == rhs.hasJitter
        && lhs.hasBitrate == rhs.hasBitrate;
}

inline bool operator!=(const RtpStreamInfo& lhs, const RtpStreamInfo& rhs)
{
    return !(lhs == rhs);
}

struct DiagnosticEvent {
    qint64 timestampMs = 0;
    QString type;
    QString category;
    QString source;
    QString title;
    QString summary;
    QString severity = "info";
    QString evidence;
    QString recommendation;
    QString protocol;
    qint64 frameNumber = -1;
    qint64 videoFrameNo = -1;
    qint64 gopIndex = -1;
    QMap<QString, QString> rawFields;
};

inline bool operator==(const DiagnosticEvent& lhs, const DiagnosticEvent& rhs)
{
    return lhs.timestampMs == rhs.timestampMs
        && lhs.type == rhs.type
        && lhs.category == rhs.category
        && lhs.source == rhs.source
        && lhs.title == rhs.title
        && lhs.summary == rhs.summary
        && lhs.severity == rhs.severity
        && lhs.evidence == rhs.evidence
        && lhs.recommendation == rhs.recommendation
        && lhs.protocol == rhs.protocol
        && lhs.frameNumber == rhs.frameNumber
        && lhs.videoFrameNo == rhs.videoFrameNo
        && lhs.gopIndex == rhs.gopIndex
        && lhs.rawFields == rhs.rawFields;
}

inline bool operator!=(const DiagnosticEvent& lhs, const DiagnosticEvent& rhs)
{
    return !(lhs == rhs);
}

inline QDataStream& operator<<(QDataStream& out, const PacketSummary& s) {
    out << s.frameNumber << s.timestamp << s.srcIp << s.dstIp << s.protocol << s.length << s.info
        << s.status << s.rtpSeq << s.videoFrameNo
        << s.hasSeqGap << s.lossCount
        << s.naluType << s.isKeyframe << s.fuStart << s.fuEnd
        << s.isComplete << static_cast<qint32>(s.healthStatus)
        << static_cast<qint32>(s.truthSource)
        << s.isKeepAlive;
    return out;
}
inline QDataStream& operator>>(QDataStream& in, PacketSummary& s) {
    in >> s.frameNumber >> s.timestamp >> s.srcIp >> s.dstIp >> s.protocol >> s.length >> s.info
       >> s.status >> s.rtpSeq >> s.videoFrameNo;
    // Backward-compatible: new fields may be absent from older senders
    if (!in.atEnd()) {
        in >> s.hasSeqGap >> s.lossCount
           >> s.naluType >> s.isKeyframe >> s.fuStart >> s.fuEnd
           >> s.isComplete;
        qint32 hs = 0;
        in >> hs;
        s.healthStatus = static_cast<PacketSummary::Health>(hs);

        if (!in.atEnd()) {
            qint32 ts = 0;
            in >> ts;
            s.truthSource = static_cast<PacketSummary::TruthSource>(ts);
            
            if (!in.atEnd()) {
                in >> s.isKeepAlive;
            }
        }
    }
    return in;
}

} // namespace nccs

// Register types for Qt signal/slot cross-thread delivery
Q_DECLARE_METATYPE(nccs::SDPInfo)
Q_DECLARE_METATYPE(nccs::SDPMediaDesc)
Q_DECLARE_METATYPE(nccs::RTPStats)
Q_DECLARE_METATYPE(nccs::Anomaly)
Q_DECLARE_METATYPE(nccs::CodecScore)
Q_DECLARE_METATYPE(nccs::GOPMetrics)
Q_DECLARE_METATYPE(nccs::SignalingRecord)
Q_DECLARE_METATYPE(nccs::StreamMetadata)
Q_DECLARE_METATYPE(nccs::ProbeSummary)
Q_DECLARE_METATYPE(nccs::PacketSummary)
