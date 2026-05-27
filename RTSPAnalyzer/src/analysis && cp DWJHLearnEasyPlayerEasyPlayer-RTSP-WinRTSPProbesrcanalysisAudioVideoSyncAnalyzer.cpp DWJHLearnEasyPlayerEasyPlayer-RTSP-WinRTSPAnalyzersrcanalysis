#pragma once

#include "AudioVideoSyncModels.h"
#include <QMutex>
#include <QVector>
#include <QMap>
#include <cmath>

namespace nccs {

/**
 * @class AudioVideoSyncAnalyzer
 *
 * @brief Thread-safe analyzer for audio-video synchronization in RTP streams.
 *
 * Architecture:
 * - Maintains separate timestamp mappings for video (GOP-based) and audio (frame-based)
 * - Uses a circular buffer (3000 samples, ~25-50 minutes at 1-2 Hz) for historical data
 * - Performs periodic sampling (1-2 samples per second) to reduce memory and CPU overhead
 * - State machine transitions based on delay thresholds (100ms, 300ms)
 * - Automatic diagnostics generation based on sync status and trends
 *
 * Performance targets:
 * - Single update: < 0.1ms
 * - Memory overhead: < 2MB for full history (3000 samples)
 * - Thread-safe: All public methods use mutex protection
 *
 * Timing model:
 * - Video uses variable clock rate (typically 90kHz for H.264/H.265)
 * - Audio uses fixed 48kHz clock rate (standard for RTSP)
 * - Both mapped to real time (ms) for delay calculation
 * - Positive delay: video leads audio; Negative: audio leads video
 */
class AudioVideoSyncAnalyzer {
public:
    AudioVideoSyncAnalyzer();
    ~AudioVideoSyncAnalyzer() = default;

    // Non-copyable
    AudioVideoSyncAnalyzer(const AudioVideoSyncAnalyzer&) = delete;
    AudioVideoSyncAnalyzer& operator=(const AudioVideoSyncAnalyzer&) = delete;

    /**
     * @brief Add a video GOP timestamp to the analyzer.
     *
     * Called when a video GOP (keyframe) is detected in the stream.
     *
     * @param timestampUs RTP timestamp in microseconds (from RTP header or derived from PTS)
     * @param gopIndex Sequential GOP counter (for diagnostics)
     * @param clockRateHz Video clock rate in Hz (typically 90000 for H.264/H.265)
     */
    void addVideoGopTimestamp(qint64 timestampUs, int gopIndex, int clockRateHz = 90000);

    /**
     * @brief Add an audio frame timestamp to the analyzer.
     *
     * Called when an audio frame or packet arrives in the stream.
     *
     * @param timestampUs RTP timestamp in microseconds
     * @param audioFrameNum Sequential audio frame counter
     * @param clockRateHz Audio clock rate in Hz (typically 48000)
     */
    void addAudioFrameTimestamp(qint64 timestampUs, int audioFrameNum, int clockRateHz = 48000);

    /**
     * @brief Get current synchronization metrics.
     *
     * Includes status, delay statistics, and diagnostic information.
     * Builds metrics from the sample history and current stream state.
     *
     * @return AudioVideoSyncMetrics with current state
     */
    AudioVideoSyncMetrics getCurrentMetrics() const;

    /**
     * @brief Get recent historical samples.
     *
     * Retrieves sync samples for trending analysis and visualization.
     *
     * @param limit Maximum number of samples to return (0 = all)
     * @return Vector of recent samples in chronological order (oldest to newest)
     */
    QVector<AudioVideoSyncSample> getHistoricalSamples(int limit = 100) const;

    /**
     * @brief Clear all historical data and reset to initial state.
     *
     * Used when switching streams or resetting analysis session.
     * Retains no previous timing information.
     */
    void reset();

private:
    // Constants
    static constexpr int MAX_SAMPLES = 3000;              ///< Maximum circular buffer size
    static constexpr qint64 SAMPLE_INTERVAL_MS = 500;    ///< Minimum interval between samples (ms)
    static constexpr double SYNC_THRESHOLD_MS = 100.0;   ///< Threshold for synchronized state
    static constexpr double MILD_DESYNC_THRESHOLD = 300.0; ///< Threshold for mild desync

    // RTP timestamp tracking with clock rate
    struct TimestampMapping {
        qint64 rtpTimestampUs = 0;    ///< RTP timestamp in microseconds
        qint64 realTimeMs = 0;         ///< Session-relative real time (ms)
        int index = 0;                 ///< GOP index or frame number
        int clockRateHz = 48000;       ///< Clock rate for this stream (Hz)
    };

    mutable QMutex m_mutex;

    // Core data structures
    QVector<AudioVideoSyncSample> m_samples;    ///< Circular buffer of sync samples
    int m_sampleIndex = 0;                       ///< Current write position in buffer

    // Latest timestamp mappings
    TimestampMapping m_lastVideoMapping;         ///< Last video GOP timestamp
    TimestampMapping m_lastAudioMapping;         ///< Last audio frame timestamp

    // Accumulator for periodic sampling
    qint64 m_lastSampleTimeMs = 0;              ///< Last time a sample was recorded
    qint64 m_videoTimestampAccum = 0;           ///< Accumulated video timestamp
    qint64 m_audioTimestampAccum = 0;           ///< Accumulated audio timestamp
    int m_videoSampleCount = 0;                  ///< Count for averaging
    int m_audioSampleCount = 0;                  ///< Count for averaging

    // Statistics for delay calculation
    qint64 m_sessionStartMs = 0;                 ///< Session start time
    quint64 m_totalVideoGops = 0;                ///< Total video GOPs processed
    quint64 m_totalAudioFrames = 0;              ///< Total audio frames processed
    qint64 m_lastVideoUpdateMs = 0;              ///< Last video update time
    qint64 m_lastAudioUpdateMs = 0;              ///< Last audio update time

    // Private helper methods

    /**
     * @brief Convert RTP timestamp to real time (ms).
     *
     * Uses the most recent valid timestamp mapping for calibration.
     * Accounts for different clock rates between audio and video.
     *
     * @param rtpTimestampUs RTP timestamp in microseconds
     * @param clockRateHz Clock rate in Hz (typically 48000 for audio, 90000 for video)
     * @return Real time in milliseconds (session-relative)
     */
    qint64 rtpToRealTimeMs(qint64 rtpTimestampUs, int clockRateHz) const;

    /**
     * @brief Check if enough time has elapsed for a new sample.
     *
     * Prevents excessive sampling and memory consumption.
     *
     * @return true if a new sample should be recorded
     */
    bool shouldSample() const;

    /**
     * @brief Add a new sample to the circular buffer.
     *
     * Overwrites oldest sample if buffer is full.
     *
     * @param sample The sync sample to add
     */
    void addSample(const AudioVideoSyncSample& sample);

    /**
     * @brief Calculate delay and attempt to record a sync sample.
     *
     * Called after each timestamp update. Returns true if a sample
     * was actually recorded (i.e., both audio and video data exist
     * and enough time has elapsed).
     *
     * @return true if sample was added
     */
    bool recordSyncSample();

    /**
     * @brief Compute delay statistics from recent samples.
     *
     * Calculates average, standard deviation, min, and max delays
     * across all samples in the buffer.
     *
     * @param avgMs [out] Average delay in milliseconds
     * @param stdDevMs [out] Standard deviation in milliseconds
     * @param maxMs [out] Maximum delay in milliseconds
     * @param minMs [out] Minimum delay in milliseconds
     */
    void computeDelayStatistics(double& avgMs, double& stdDevMs,
                                 double& maxMs, double& minMs) const;

    /**
     * @brief Determine sync status from current delay.
     *
     * Implements the state machine:
     * - |delay| < 100ms → SYNCHRONIZED
     * - 100ms ≤ |delay| < 300ms → MILD_DESYNC
     * - |delay| ≥ 300ms → SEVERE_DESYNC
     *
     * @param delayMs Current delay in milliseconds
     * @return Appropriate SyncStatus for this delay
     */
    SyncStatus determineStatus(double delayMs) const;

    /**
     * @brief Generate diagnostic messages based on status and trends.
     *
     * Fills primaryIssue and secondaryIssues fields in metrics
     * based on sync status, delay magnitude, and stream health.
     *
     * @param metrics [in/out] Metrics to populate with diagnostics
     * @param delayMs Current delay in milliseconds
     */
    void generateDiagnostics(AudioVideoSyncMetrics& metrics, double delayMs) const;

    /**
     * @brief Get current time in ms (session-relative).
     *
     * @return Current time relative to session start
     */
    qint64 getCurrentTimeMs() const;
};

} // namespace nccs
