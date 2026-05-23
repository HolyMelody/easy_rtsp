#include "AudioVideoSyncAnalyzer.h"
#include <QDateTime>
#include <algorithm>
#include <cmath>
#include <limits>

namespace nccs {

AudioVideoSyncAnalyzer::AudioVideoSyncAnalyzer()
    : m_sampleIndex(0),
      m_lastSampleTimeMs(0),
      m_videoTimestampAccum(0),
      m_audioTimestampAccum(0),
      m_videoSampleCount(0),
      m_audioSampleCount(0),
      m_sessionStartMs(QDateTime::currentMSecsSinceEpoch()),
      m_totalVideoGops(0),
      m_totalAudioFrames(0),
      m_lastVideoUpdateMs(0),
      m_lastAudioUpdateMs(0)
{
    m_samples.reserve(MAX_SAMPLES);
}

void AudioVideoSyncAnalyzer::addVideoGopTimestamp(qint64 timestampUs, int gopIndex, int clockRateHz)
{
    QMutexLocker locker(&m_mutex);

    qint64 currentTimeMs = getCurrentTimeMs();

    // Update video mapping
    m_lastVideoMapping.rtpTimestampUs = timestampUs;
    m_lastVideoMapping.realTimeMs = currentTimeMs;
    m_lastVideoMapping.index = gopIndex;
    m_lastVideoMapping.clockRateHz = clockRateHz;

    // Accumulate for sampling
    m_videoTimestampAccum += timestampUs;
    m_videoSampleCount++;
    m_totalVideoGops++;
    m_lastVideoUpdateMs = currentTimeMs;

    // Attempt to record a sync sample if conditions are met
    recordSyncSample();
}

void AudioVideoSyncAnalyzer::addAudioFrameTimestamp(qint64 timestampUs, int audioFrameNum, int clockRateHz)
{
    QMutexLocker locker(&m_mutex);

    qint64 currentTimeMs = getCurrentTimeMs();

    // Update audio mapping
    m_lastAudioMapping.rtpTimestampUs = timestampUs;
    m_lastAudioMapping.realTimeMs = currentTimeMs;
    m_lastAudioMapping.index = audioFrameNum;
    m_lastAudioMapping.clockRateHz = clockRateHz;

    // Accumulate for sampling
    m_audioTimestampAccum += timestampUs;
    m_audioSampleCount++;
    m_totalAudioFrames++;
    m_lastAudioUpdateMs = currentTimeMs;

    // Attempt to record a sync sample if conditions are met
    recordSyncSample();
}

AudioVideoSyncMetrics AudioVideoSyncAnalyzer::getCurrentMetrics() const
{
    QMutexLocker locker(&m_mutex);

    AudioVideoSyncMetrics metrics;
    qint64 currentTimeMs = getCurrentTimeMs();
    metrics.timestampMs = currentTimeMs;

    // Check stream availability
    bool hasVideoData = (m_totalVideoGops > 0);
    bool hasAudioData = (m_totalAudioFrames > 0);

    // If no samples collected yet, return waiting state
    if (m_samples.isEmpty()) {
        metrics.status = SyncStatus::WAITING_FOR_DATA;
        if (!hasVideoData) {
            metrics.secondaryIssues.append("No video data received");
        }
        if (!hasAudioData) {
            metrics.secondaryIssues.append("No audio data received");
        }
        if (hasVideoData && !hasAudioData) {
            metrics.primaryIssue = "Waiting for audio data";
        } else if (hasAudioData && !hasVideoData) {
            metrics.primaryIssue = "Waiting for video data";
        } else {
            metrics.primaryIssue = "Waiting for audio and video data";
        }
        return metrics;
    }

    // Determine stream-only status
    if (hasVideoData && !hasAudioData) {
        metrics.status = SyncStatus::VIDEO_ONLY;
        metrics.primaryIssue = "Video only - no audio stream detected";
        return metrics;
    }

    if (hasAudioData && !hasVideoData) {
        metrics.status = SyncStatus::AUDIO_ONLY;
        metrics.primaryIssue = "Audio only - no video stream detected";
        return metrics;
    }

    // Get latest delay sample
    const AudioVideoSyncSample& latestSample = m_samples.back();
    metrics.videoToAudioDelayMs = latestSample.delayMs;

    // Compute statistics from recent samples
    double avgMs = 0.0;
    double stdDevMs = 0.0;
    double maxMs = 0.0;
    double minMs = 0.0;
    computeDelayStatistics(avgMs, stdDevMs, maxMs, minMs);

    metrics.maxDelayMs = maxMs;
    metrics.minDelayMs = minMs;
    metrics.delayStdDevMs = stdDevMs;

    // Determine status based on current delay
    metrics.status = determineStatus(metrics.videoToAudioDelayMs);

    // Generate diagnostics
    generateDiagnostics(metrics, metrics.videoToAudioDelayMs);

    return metrics;
}

QVector<AudioVideoSyncSample> AudioVideoSyncAnalyzer::getHistoricalSamples(int limit) const
{
    QMutexLocker locker(&m_mutex);

    QVector<AudioVideoSyncSample> result;

    if (m_samples.isEmpty()) {
        return result;
    }

    // If limit is 0 or >= current size, return all samples
    if (limit <= 0 || limit >= m_samples.size()) {
        return m_samples;
    }

    // Return the last 'limit' samples
    int startIdx = m_samples.size() - limit;
    result = m_samples.mid(startIdx);

    return result;
}

void AudioVideoSyncAnalyzer::reset()
{
    QMutexLocker locker(&m_mutex);

    m_samples.clear();
    m_sampleIndex = 0;

    m_lastVideoMapping = TimestampMapping();
    m_lastAudioMapping = TimestampMapping();

    m_lastSampleTimeMs = 0;
    m_videoTimestampAccum = 0;
    m_audioTimestampAccum = 0;
    m_videoSampleCount = 0;
    m_audioSampleCount = 0;

    m_sessionStartMs = QDateTime::currentMSecsSinceEpoch();
    m_totalVideoGops = 0;
    m_totalAudioFrames = 0;
    m_lastVideoUpdateMs = 0;
    m_lastAudioUpdateMs = 0;
}

qint64 AudioVideoSyncAnalyzer::rtpToRealTimeMs(qint64 rtpTimestampUs, int clockRateHz) const
{
    // Simple linear interpolation: convert RTP timestamp to real time
    // Using the stored mappings as reference points
    // For now, a simple approach: use the most recent valid mapping as reference

    if (m_lastVideoMapping.rtpTimestampUs == 0 && m_lastAudioMapping.rtpTimestampUs == 0) {
        // No reference yet - use current time
        return getCurrentTimeMs();
    }

    // Use the more recent mapping as reference
    const TimestampMapping& ref = (m_lastVideoMapping.realTimeMs > m_lastAudioMapping.realTimeMs)
                                   ? m_lastVideoMapping
                                   : m_lastAudioMapping;

    if (ref.rtpTimestampUs == 0) {
        return getCurrentTimeMs();
    }

    // Linear conversion: RTP timestamp difference / clock rate = time difference
    // RTP clock rate determines how many timestamp units pass per second
    qint64 rtpDiffUs = rtpTimestampUs - ref.rtpTimestampUs;

    // Convert RTP difference to milliseconds
    // clock rate is in Hz, so we need to divide by (clockRate / 1000) to get ms
    qint64 timeDiffMs = (rtpDiffUs * 1000) / clockRateHz;
    qint64 realTimeMs = ref.realTimeMs + timeDiffMs;

    return realTimeMs;
}

bool AudioVideoSyncAnalyzer::shouldSample() const
{
    qint64 currentTimeMs = getCurrentTimeMs();
    return (currentTimeMs - m_lastSampleTimeMs) >= SAMPLE_INTERVAL_MS;
}

void AudioVideoSyncAnalyzer::addSample(const AudioVideoSyncSample& sample)
{
    if (m_samples.size() < MAX_SAMPLES) {
        m_samples.append(sample);
    } else {
        // Circular buffer: overwrite oldest sample
        m_samples[m_sampleIndex] = sample;
        m_sampleIndex = (m_sampleIndex + 1) % MAX_SAMPLES;
    }
}

bool AudioVideoSyncAnalyzer::recordSyncSample()
{
    // Check if we have both video and audio data
    if (m_lastVideoMapping.rtpTimestampUs == 0 || m_lastAudioMapping.rtpTimestampUs == 0) {
        return false;
    }

    // Check if enough time has passed for sampling
    if (!shouldSample()) {
        return false;
    }

    // Create sample from current state
    qint64 currentTimeMs = getCurrentTimeMs();

    AudioVideoSyncSample sample;
    sample.timestampMs = currentTimeMs;

    // Calculate delay: video_time - audio_time
    // Using RTP timestamps converted to real time
    qint64 videoRealTimeMs = rtpToRealTimeMs(m_lastVideoMapping.rtpTimestampUs,
                                               m_lastVideoMapping.clockRateHz);
    qint64 audioRealTimeMs = rtpToRealTimeMs(m_lastAudioMapping.rtpTimestampUs,
                                               m_lastAudioMapping.clockRateHz);

    sample.delayMs = static_cast<double>(videoRealTimeMs - audioRealTimeMs);
    sample.videoFrameNumber = m_lastVideoMapping.index;
    sample.audioSampleNumber = m_lastAudioMapping.index;
    sample.status = determineStatus(sample.delayMs);

    // Add the sample
    addSample(sample);
    m_lastSampleTimeMs = currentTimeMs;

    // Reset accumulators
    m_videoTimestampAccum = 0;
    m_audioTimestampAccum = 0;
    m_videoSampleCount = 0;
    m_audioSampleCount = 0;

    return true;
}

void AudioVideoSyncAnalyzer::computeDelayStatistics(double& avgMs, double& stdDevMs,
                                                     double& maxMs, double& minMs) const
{
    if (m_samples.isEmpty()) {
        avgMs = 0.0;
        stdDevMs = 0.0;
        maxMs = 0.0;
        minMs = 0.0;
        return;
    }

    // Calculate average
    double sum = 0.0;
    double minDelay = std::numeric_limits<double>::max();
    double maxDelay = std::numeric_limits<double>::lowest();

    for (const auto& sample : m_samples) {
        sum += sample.delayMs;
        minDelay = std::min(minDelay, sample.delayMs);
        maxDelay = std::max(maxDelay, sample.delayMs);
    }

    avgMs = sum / m_samples.size();
    maxMs = maxDelay;
    minMs = minDelay;

    // Calculate standard deviation
    double sumSqDiff = 0.0;
    for (const auto& sample : m_samples) {
        double diff = sample.delayMs - avgMs;
        sumSqDiff += diff * diff;
    }

    stdDevMs = std::sqrt(sumSqDiff / m_samples.size());
}

SyncStatus AudioVideoSyncAnalyzer::determineStatus(double delayMs) const
{
    // Use absolute value of delay for status determination
    double absDelay = std::fabs(delayMs);

    if (absDelay < SYNC_THRESHOLD_MS) {
        return SyncStatus::SYNCHRONIZED;
    } else if (absDelay < MILD_DESYNC_THRESHOLD) {
        return SyncStatus::MILD_DESYNC;
    } else {
        return SyncStatus::SEVERE_DESYNC;
    }
}

void AudioVideoSyncAnalyzer::generateDiagnostics(AudioVideoSyncMetrics& metrics, double delayMs) const
{
    metrics.secondaryIssues.clear();

    // Generate diagnostics based on status
    switch (metrics.status) {
        case SyncStatus::WAITING_FOR_DATA:
            metrics.primaryIssue = "Waiting for audio and video data";
            if (m_totalVideoGops == 0) {
                metrics.secondaryIssues.append("No video data received");
            }
            if (m_totalAudioFrames == 0) {
                metrics.secondaryIssues.append("No audio data received");
            }
            break;

        case SyncStatus::VIDEO_ONLY:
            metrics.primaryIssue = "Video only stream detected";
            metrics.secondaryIssues.append("Audio track missing - cannot analyze sync");
            break;

        case SyncStatus::AUDIO_ONLY:
            metrics.primaryIssue = "Audio only stream detected";
            metrics.secondaryIssues.append("Video track missing - cannot analyze sync");
            break;

        case SyncStatus::SYNCHRONIZED:
            metrics.primaryIssue = "";  // Empty for synchronized
            if (metrics.delayStdDevMs > 50.0) {
                metrics.secondaryIssues.append("Moderate jitter detected in sync timing");
            }
            break;

        case SyncStatus::MILD_DESYNC:
            if (delayMs > 0) {
                metrics.primaryIssue = QString("Video leads audio by %1 ms").arg(static_cast<qint64>(delayMs));
            } else {
                metrics.primaryIssue = QString("Audio leads video by %1 ms").arg(static_cast<qint64>(-delayMs));
            }
            metrics.secondaryIssues.append("A/V sync drift detected - may cause lip-sync issues");
            if (metrics.delayStdDevMs > 100.0) {
                metrics.secondaryIssues.append("High variance in delay measurements");
            }
            break;

        case SyncStatus::SEVERE_DESYNC:
            if (delayMs > 0) {
                metrics.primaryIssue = QString("SEVERE: Video leads audio by %1 ms").arg(static_cast<qint64>(delayMs));
            } else {
                metrics.primaryIssue = QString("SEVERE: Audio leads video by %1 ms").arg(static_cast<qint64>(-delayMs));
            }
            metrics.secondaryIssues.append("Critical A/V sync error detected");
            metrics.secondaryIssues.append("Check encoder/source configuration");
            metrics.secondaryIssues.append("Network jitter or buffer misalignment likely");
            break;

        default:
            metrics.primaryIssue = "Unknown sync status";
            break;
    }

    // Additional diagnostics based on stream health
    if (m_totalVideoGops > 0 && m_totalAudioFrames > 0) {
        qint64 currentTime = getCurrentTimeMs();
        qint64 videoAgeMs = currentTime - m_lastVideoUpdateMs;
        qint64 audioAgeMs = currentTime - m_lastAudioUpdateMs;

        if (videoAgeMs > 5000) {
            metrics.secondaryIssues.append("Video stream stalled (> 5s)");
        }
        if (audioAgeMs > 5000) {
            metrics.secondaryIssues.append("Audio stream stalled (> 5s)");
        }

        if (std::abs(videoAgeMs - audioAgeMs) > 2000) {
            metrics.secondaryIssues.append("Asymmetric stream update rates detected");
        }
    }
}

qint64 AudioVideoSyncAnalyzer::getCurrentTimeMs() const
{
    return QDateTime::currentMSecsSinceEpoch() - m_sessionStartMs;
}

} // namespace nccs
