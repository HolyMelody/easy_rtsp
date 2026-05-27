#pragma once

#include <QWidget>
#include <QByteArray>
#include <QFrame>
#include <QTableWidget>
#include <QLabel>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QScrollArea>

#include "analysis/AudioVideoSyncModels.h"

namespace nccs {

class AudioVideoSyncChartWidget;
class AudioWaveformWidget;

/**
 * @brief AudioAnalysisWidget - Display audio stream sync analysis and metrics
 *
 * Presents a 3-column layout showing:
 * - Left: Audio stream metadata (codec, sample rate, bitrate, packet stats)
 * - Center: Sync status panel (current delay, status badge, buffer indicators)
 * - Right: Recommendations (primary/secondary issues, suggested actions)
 *
 * Supports theme switching and maintains visual consistency with DesignTokens.
 */
class AudioAnalysisWidget : public QWidget {
    Q_OBJECT

public:
    explicit AudioAnalysisWidget(QWidget* parent = nullptr);
    ~AudioAnalysisWidget();

    /**
     * @brief Set audio stream metadata and update display
     * @param info Audio stream information (codec, sample rate, etc.)
     */
    void setAudioStreamInfo(const AudioStreamInfo& info);

    /**
     * @brief Update synchronization metrics and refresh display
     * @param metrics Current audio-video sync metrics
     */
    void setSyncMetrics(const AudioVideoSyncMetrics& metrics);

    /**
     * @brief Update historical sync data for trending
     * @param samples History of sync measurements
     */
    void updateHistoricalSamples(const QVector<AudioVideoSyncSample>& samples);

    /**
     * @brief Update waveform visualization with real PCM audio data
     * @param pcm Latest PCM audio window (16-bit signed interleaved samples)
     * @param sampleRate Sample rate in Hz
     * @param channels Channel count
     */
    void setAudioPcmData(const QByteArray& pcm, int sampleRate, int channels);

    /**
     * @brief Clear all displayed data
     */
    void clear();

signals:
    /**
     * @brief Signal emitted when user requests data refresh
     */
    void refreshRequested();

private:
    /**
     * @brief Initialize layout and create UI components
     */
    void initializeUI();

    /**
     * @brief Apply theme-aware styling to all components
     */
    void applyTheme();

    /**
     * @brief Update the left panel with audio stream info
     */
    void updateAudioStreamPanel();

    /**
     * @brief Update the center panel with sync status
     */
    void updateSyncStatusPanel();

    /**
     * @brief Update the right panel with recommendations
     */
    void updateRecommendationsPanel();

    /**
     * @brief Get display color for a sync status
     * @param status Sync status enumeration
     * @return Color string suitable for QSS
     */
    QString colorForStatus(SyncStatus status) const;

    /**
     * @brief Get display text for a sync status
     * @param status Sync status enumeration
     * @return Localized status text
     */
    QString statusText(SyncStatus status) const;

    /**
     * @brief Refresh the sync chart and summary copy
     */
    void updateSyncVisualization();

    /**
     * @brief Refresh the waveform summary copy
     */
    void updateWaveformVisualizationSummary();

    // ===== Visualization area =====
    QScrollArea* m_scrollArea = nullptr;
    QWidget* m_contentWidget = nullptr;
    QFrame* m_syncChartContainer = nullptr;
    AudioVideoSyncChartWidget* m_syncChartWidget = nullptr;
    QLabel* m_syncVisualizationSummaryLabel = nullptr;
    QFrame* m_waveformContainer = nullptr;
    AudioWaveformWidget* m_waveformWidget = nullptr;
    QLabel* m_waveformSummaryLabel = nullptr;

    // ===== Component storage =====
    // Left panel: Audio stream info
    QFrame* m_streamInfoContainer = nullptr;
    QTableWidget* m_streamInfoTable = nullptr;

    // Center panel: Sync status
    QFrame* m_syncStatusContainer = nullptr;
    QLabel* m_delayValueLabel = nullptr;
    QLabel* m_statusBadgeLabel = nullptr;
    QLabel* m_audioBufferLabel = nullptr;
    QLabel* m_videoBufferLabel = nullptr;

    // Right panel: Recommendations
    QFrame* m_recommendationsContainer = nullptr;
    QLabel* m_primaryIssueLabel = nullptr;
    QTableWidget* m_secondaryIssuesTable = nullptr;
    QLabel* m_suggestedActionsLabel = nullptr;

    // Main layout
    QVBoxLayout* m_mainLayout = nullptr;

    // ===== Data storage =====
    AudioStreamInfo m_currentStreamInfo;
    AudioVideoSyncMetrics m_currentMetrics;
    QVector<AudioVideoSyncSample> m_historicalSamples;
};

} // namespace nccs
