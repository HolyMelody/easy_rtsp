#pragma once

#include <QWidget>
#include <QVector>
#include <qcustomplot.h>
#include "analysis/AudioVideoSyncModels.h"
#include "ThemeManager.h"

namespace nccs {

/**
 * @brief AudioVideoSyncChartWidget - Time-series visualization of audio-video synchronization
 *
 * Displays audio-video delay over time with three background zones:
 * - Green (0-100ms): Synchronized state
 * - Yellow (100-300ms): Mild desynchronization warning
 * - Red (>300ms): Severe desynchronization critical state
 *
 * Features:
 * - Real-time delay curve (blue line)
 * - Current value marker (large red dot)
 * - Historical extrema (small cross markers)
 * - Auto-scaling Y-axis based on data range
 * - Fixed time-window scrolling (displays latest ~100 samples)
 * - Hover tooltips showing delay value and sync status
 * - Double-click to reset zoom
 * - Theme-aware colors (light/dark mode support)
 *
 * Performance: Single update < 50ms on typical hardware.
 */
class AudioVideoSyncChartWidget : public QWidget {
    Q_OBJECT

public:
    explicit AudioVideoSyncChartWidget(QWidget* parent = nullptr);
    ~AudioVideoSyncChartWidget();

    /**
     * @brief Update the chart with historical synchronization samples
     * @param samples Vector of sync measurements (time-series data)
     *
     * Displays up to the latest 100 samples. If more are provided,
     * only the trailing 100 are shown. Chart auto-scales Y-axis
     * to fit the data range with padding.
     */
    void updateSyncHistory(const QVector<AudioVideoSyncSample>& samples);

    /**
     * @brief Set current metrics and update the real-time indicator
     * @param metrics Current audio-video sync metrics
     *
     * Updates the current value marker (red dot) and tooltip.
     * Call this frequently for real-time updates; the chart redraws
     * efficiently without full recalculation.
     */
    void setCurrentMetrics(const AudioVideoSyncMetrics& metrics);

    /**
     * @brief Clear all chart data and reset to initial state
     */
    void clear();

protected:
    /**
     * @brief Handle window resize to maintain responsive layout
     */
    void resizeEvent(QResizeEvent* event) override;

private:
    // ===== Private methods =====

    /**
     * @brief Initialize the QCustomPlot with axes, grid, and styling
     */
    void setupPlot();

    /**
     * @brief Apply theme colors from ThemeManager (light/dark support)
     */
    void updateTheme();

    /**
     * @brief Redraw zone backgrounds (sync/warn/critical regions)
     *
     * Called when zooming or data updates require zone repositioning.
     */
    void updateZones();

    /**
     * @brief Update the current value marker position and appearance
     */
    void updateCurrentMarker();

    /**
     * @brief Calculate appropriate Y-axis scale based on data range
     * @param minVal Minimum delay value in data
     * @param maxVal Maximum delay value in data
     * @return Pair of (lower, upper) axis bounds with padding
     */
    QPair<double, double> calculateYAxisBounds(double minVal, double maxVal) const;

    /**
     * @brief Format tooltip text for a delay value
     * @param delayMs Delay in milliseconds
     * @param status Synchronization status
     * @return Formatted tooltip string
     */
    QString formatTooltip(double delayMs, SyncStatus status) const;

    /**
     * @brief Get color for a given sync status (theme-aware)
     * @param status Sync status enumeration
     * @return RGB color string
     */
    QColor colorForStatus(SyncStatus status) const;

    /**
     * @brief Slot: Handle ThemeManager mode change
     * @param mode New theme mode (Light or Dark)
     */
    void onThemeModeChanged(nccs::ThemeManager::Mode mode);

    /**
     * @brief Slot: Handle mouse hover over chart for tooltips
     * @param event Mouse event
     */
    void onMouseMove(QMouseEvent* event);

    /**
     * @brief Slot: Handle double-click to reset zoom/pan
     * @param event Mouse event
     */
    void onDoubleClick(QMouseEvent* event);

    // ===== Data storage =====
    QVector<AudioVideoSyncSample> m_samples;      ///< Current historical samples
    AudioVideoSyncMetrics m_currentMetrics;       ///< Current real-time metrics
    QVector<double> m_timeAxis;                   ///< X-axis time values (seconds)
    QVector<double> m_delayValues;                ///< Y-axis delay values (ms)
    double m_maxYValue = 500.0;                   ///< Upper bound of Y-axis for scaling

    // ===== QCustomPlot components =====
    QCustomPlot* m_plot = nullptr;                ///< Main plot widget
    QCPGraph* m_delayGraph = nullptr;             ///< Primary delay curve (blue line)
    QCPItemRect* m_syncZone = nullptr;            ///< Background: 0-100ms (green)
    QCPItemRect* m_warnZone = nullptr;            ///< Background: 100-300ms (yellow)
    QCPItemRect* m_criticalZone = nullptr;        ///< Background: >300ms (red)
    QCPItemScatter* m_currentMarker = nullptr;    ///< Current value indicator (red dot)
    QCPItemText* m_currentLabel = nullptr;        ///< Current value tooltip
    QVector<QCPItemScatter*> m_extremaMarkers;    ///< Min/max history markers

    // ===== Configuration =====
    static constexpr int MAX_SAMPLES = 100;       ///< Maximum samples to display
    static constexpr int ZONE_ALPHA = 30;         ///< Zone background opacity (0-255)
    static constexpr double PADDING_RATIO = 0.15; ///< Y-axis padding as ratio of range
};

} // namespace nccs
