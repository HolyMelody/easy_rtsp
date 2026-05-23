#pragma once

#include <QWidget>
#include <QFrame>
#include <QTableWidget>
#include <QLabel>
#include <QVBoxLayout>
#include <QHBoxLayout>

#include "analysis/AudioVideoSyncModels.h"

namespace nccs {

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
    QHBoxLayout* m_mainLayout = nullptr;

    // ===== Data storage =====
    AudioStreamInfo m_currentStreamInfo;
    AudioVideoSyncMetrics m_currentMetrics;
    QVector<AudioVideoSyncSample> m_historicalSamples;
};

} // namespace nccs
