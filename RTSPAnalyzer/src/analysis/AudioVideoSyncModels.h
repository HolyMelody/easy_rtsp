#pragma once

#include <QString>
#include <QVector>
#include <QMap>
#include <QVariant>
#include <QMetaType>

namespace nccs {

/**
 * @brief Audio stream synchronization status enumeration
 */
enum class SyncStatus {
    WAITING_FOR_DATA,   ///< Waiting for sufficient data to establish sync
    SYNCHRONIZED,       ///< In sync (delay < 100ms)
    MILD_DESYNC,       ///< Mild desynchronization (100-300ms)
    SEVERE_DESYNC,     ///< Severe desynchronization (> 300ms)
    AUDIO_ONLY,        ///< Audio stream only, no video
    VIDEO_ONLY         ///< Video stream only, no audio
};

/**
 * @brief Audio stream metadata (Phase 1)
 *
 * Captures audio stream configuration and statistics for sync analysis.
 * All timestamps use microseconds (us) for precision.
 */
struct AudioStreamInfo {
    int payloadType = 0;              ///< RTP payload type
    QString codec;                    ///< Codec name (AAC, Opus, G.711, etc.)
    int sampleRate = 0;               ///< Sample rate in Hz (48000, 16000, etc.)
    int channels = 0;                 ///< Channel count (1=mono, 2=stereo)
    int bitrate = 0;                  ///< Bitrate in kbps

    // Timing state (microseconds)
    qint64 firstRtpTimestampUs = -1;  ///< First RTP timestamp in microseconds
    qint64 firstRealTimeUs = -1;      ///< Real reception time in microseconds
    int lastSeqNum = 0;               ///< Last received sequence number

    // Statistics
    quint64 packetsReceived = 0;      ///< Total packets received
    quint64 packetsLost = 0;          ///< Lost packets
    int silenceFrames = 0;            ///< Silence frame count
    double averageJitterMs = 0.0;     ///< Average jitter in milliseconds
    quint64 sinkWrites = 0;           ///< Audio sink writes
    quint64 partialWrites = 0;        ///< Partial sink writes
    quint64 droppedBytes = 0;         ///< Dropped audio bytes
    quint64 backpressureEvents = 0;   ///< Backpressure events
};

/**
 * @brief Audio-video synchronization metrics
 *
 * Quantifies the temporal alignment between audio and video streams.
 * Delay values are signed: positive means video leads audio, negative means audio leads.
 * All delays are in milliseconds, all timestamps in milliseconds.
 */
struct AudioVideoSyncMetrics {
    /// Measurement timestamp (ms from session start)
    qint64 timestampMs = 0;

    /// Video-to-audio delay in milliseconds
    /// Positive: video leads audio; Negative: audio leads video
    double videoToAudioDelayMs = 0.0;

    /// Maximum observed delay in the window (ms)
    double maxDelayMs = 0.0;

    /// Minimum observed delay in the window (ms)
    double minDelayMs = 0.0;

    /// Standard deviation of delay (jitter, ms)
    double delayStdDevMs = 0.0;

    /// Current synchronization status
    SyncStatus status = SyncStatus::WAITING_FOR_DATA;

    /// Audio buffer fill percentage (0-100)
    double audioBufferFillPct = 0.0;

    /// Video buffer fill percentage (0-100)
    double videoBufferFillPct = 0.0;

    /// Primary issue description (empty if healthy)
    QString primaryIssue;

    /// Secondary issues list
    QStringList secondaryIssues;
};

/**
 * @brief Audio-video sync sample point
 *
 * A single measurement in the sync history timeline.
 * Used for trending and diagnostic visualization.
 */
struct AudioVideoSyncSample {
    /// Measurement timestamp (ms from session start)
    qint64 timestampMs = 0;

    /// Video-to-audio delay at this point (ms)
    double delayMs = 0.0;

    /// Synchronization status at this point
    SyncStatus status = SyncStatus::WAITING_FOR_DATA;

    /// Video frame number reference
    int videoFrameNumber = 0;

    /// Audio sample number reference
    int audioSampleNumber = 0;
};

/**
 * @brief Serialize AudioStreamInfo to JSON-compatible map
 * @param info The audio stream info to serialize
 * @return Map suitable for JSON conversion
 */
inline QMap<QString, QVariant> audioStreamInfoToMap(const AudioStreamInfo& info) {
    QMap<QString, QVariant> map;
    map["payloadType"] = info.payloadType;
    map["codec"] = info.codec;
    map["sampleRate"] = info.sampleRate;
    map["channels"] = info.channels;
    map["bitrate"] = info.bitrate;
    map["firstRtpTimestampUs"] = static_cast<qlonglong>(info.firstRtpTimestampUs);
    map["firstRealTimeUs"] = static_cast<qlonglong>(info.firstRealTimeUs);
    map["lastSeqNum"] = info.lastSeqNum;
    map["packetsReceived"] = static_cast<qlonglong>(info.packetsReceived);
    map["packetsLost"] = static_cast<qlonglong>(info.packetsLost);
    map["silenceFrames"] = info.silenceFrames;
    map["averageJitterMs"] = info.averageJitterMs;
    map["sinkWrites"] = static_cast<qlonglong>(info.sinkWrites);
    map["partialWrites"] = static_cast<qlonglong>(info.partialWrites);
    map["droppedBytes"] = static_cast<qlonglong>(info.droppedBytes);
    map["backpressureEvents"] = static_cast<qlonglong>(info.backpressureEvents);
    return map;
}

/**
 * @brief Serialize AudioVideoSyncMetrics to JSON-compatible map
 * @param metrics The sync metrics to serialize
 * @return Map suitable for JSON conversion
 */
inline QMap<QString, QVariant> syncMetricsToMap(const AudioVideoSyncMetrics& metrics) {
    QMap<QString, QVariant> map;
    map["timestampMs"] = static_cast<qlonglong>(metrics.timestampMs);
    map["videoToAudioDelayMs"] = metrics.videoToAudioDelayMs;
    map["maxDelayMs"] = metrics.maxDelayMs;
    map["minDelayMs"] = metrics.minDelayMs;
    map["delayStdDevMs"] = metrics.delayStdDevMs;

    const char* statusStr = "UNKNOWN";
    switch (metrics.status) {
        case SyncStatus::WAITING_FOR_DATA: statusStr = "WAITING_FOR_DATA"; break;
        case SyncStatus::SYNCHRONIZED: statusStr = "SYNCHRONIZED"; break;
        case SyncStatus::MILD_DESYNC: statusStr = "MILD_DESYNC"; break;
        case SyncStatus::SEVERE_DESYNC: statusStr = "SEVERE_DESYNC"; break;
        case SyncStatus::AUDIO_ONLY: statusStr = "AUDIO_ONLY"; break;
        case SyncStatus::VIDEO_ONLY: statusStr = "VIDEO_ONLY"; break;
    }
    map["status"] = QString(statusStr);

    map["audioBufferFillPct"] = metrics.audioBufferFillPct;
    map["videoBufferFillPct"] = metrics.videoBufferFillPct;
    map["primaryIssue"] = metrics.primaryIssue;
    map["secondaryIssues"] = metrics.secondaryIssues;
    return map;
}

/**
 * @brief Serialize AudioVideoSyncSample to JSON-compatible map
 * @param sample The sample to serialize
 * @return Map suitable for JSON conversion
 */
inline QMap<QString, QVariant> syncSampleToMap(const AudioVideoSyncSample& sample) {
    QMap<QString, QVariant> map;
    map["timestampMs"] = static_cast<qlonglong>(sample.timestampMs);
    map["delayMs"] = sample.delayMs;

    const char* statusStr = "UNKNOWN";
    switch (sample.status) {
        case SyncStatus::WAITING_FOR_DATA: statusStr = "WAITING_FOR_DATA"; break;
        case SyncStatus::SYNCHRONIZED: statusStr = "SYNCHRONIZED"; break;
        case SyncStatus::MILD_DESYNC: statusStr = "MILD_DESYNC"; break;
        case SyncStatus::SEVERE_DESYNC: statusStr = "SEVERE_DESYNC"; break;
        case SyncStatus::AUDIO_ONLY: statusStr = "AUDIO_ONLY"; break;
        case SyncStatus::VIDEO_ONLY: statusStr = "VIDEO_ONLY"; break;
    }
    map["status"] = QString(statusStr);

    map["videoFrameNumber"] = sample.videoFrameNumber;
    map["audioSampleNumber"] = sample.audioSampleNumber;
    return map;
}

} // namespace nccs

// Register types for Qt signal/slot cross-thread delivery
Q_DECLARE_METATYPE(nccs::AudioStreamInfo)
Q_DECLARE_METATYPE(nccs::AudioVideoSyncMetrics)
Q_DECLARE_METATYPE(nccs::AudioVideoSyncSample)
Q_DECLARE_METATYPE(nccs::SyncStatus)
