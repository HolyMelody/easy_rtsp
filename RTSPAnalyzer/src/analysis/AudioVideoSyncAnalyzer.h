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
 */
class AudioVideoSyncAnalyzer {
public:
    AudioVideoSyncAnalyzer();
    ~AudioVideoSyncAnalyzer() = default;

    AudioVideoSyncAnalyzer(const AudioVideoSyncAnalyzer&) = delete;
    AudioVideoSyncAnalyzer& operator=(const AudioVideoSyncAnalyzer&) = delete;

    void addVideoGopTimestamp(qint64 timestampUs, int gopIndex, int clockRateHz = 90000);
    void addAudioFrameTimestamp(qint64 timestampUs, int audioFrameNum, int clockRateHz = 48000);
    AudioVideoSyncMetrics getCurrentMetrics() const;
    QVector<AudioVideoSyncSample> getHistoricalSamples(int limit = 100) const;
    void reset();

private:
    static constexpr int MAX_SAMPLES = 3000;
    static constexpr qint64 SAMPLE_INTERVAL_MS = 500;
    static constexpr double SYNC_THRESHOLD_MS = 100.0;
    static constexpr double MILD_DESYNC_THRESHOLD = 300.0;

    struct TimestampMapping {
        qint64 rtpTimestampUs = 0;
        qint64 realTimeMs = 0;
        int index = 0;
        int clockRateHz = 48000;
    };

    mutable QMutex m_mutex;
    QVector<AudioVideoSyncSample> m_samples;
    int m_sampleIndex = 0;

    TimestampMapping m_lastVideoMapping;
    TimestampMapping m_lastAudioMapping;

    qint64 m_lastSampleTimeMs = 0;
    qint64 m_videoTimestampAccum = 0;
    qint64 m_audioTimestampAccum = 0;
    int m_videoSampleCount = 0;
    int m_audioSampleCount = 0;

    qint64 m_sessionStartMs = 0;
    quint64 m_totalVideoGops = 0;
    quint64 m_totalAudioFrames = 0;
    qint64 m_lastVideoUpdateMs = 0;
    qint64 m_lastAudioUpdateMs = 0;

    qint64 rtpToRealTimeMs(qint64 rtpTimestampUs, int clockRateHz) const;
    bool shouldSample() const;
    void addSample(const AudioVideoSyncSample& sample);
    bool recordSyncSample();
    void computeDelayStatistics(double& avgMs, double& stdDevMs,
                                 double& maxMs, double& minMs) const;
    SyncStatus determineStatus(double delayMs) const;
    void generateDiagnostics(AudioVideoSyncMetrics& metrics, double delayMs) const;
    qint64 getCurrentTimeMs() const;
};

} // namespace nccs
