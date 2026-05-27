// ============================================================================
// AUDIO VIDEO SYNC CHART WIDGET - QUICK INTEGRATION CODE SNIPPETS
// ============================================================================
//
// This file contains ready-to-copy code snippets for integrating the
// AudioVideoSyncChartWidget into AudioAnalysisWidget.
//
// Follow the sections in order and copy the code into the appropriate files.
//
// ============================================================================

// ============================================================================
// STEP 1: Update AudioAnalysisWidget.h
// ============================================================================

// Add to includes at the top of AudioAnalysisWidget.h:

#include "ui/qt/AudioVideoSyncChartWidget.h"  // Add this line


// Add to the private section of AudioAnalysisWidget class:

private:
    // ... existing members ...

    // Chart widget for audio-video sync visualization
    AudioVideoSyncChartWidget* m_syncChartWidget = nullptr;  // Add this line


// ============================================================================
// STEP 2: Update AudioAnalysisWidget::initializeUI()
// ============================================================================

// Add after you initialize other widgets (e.g., in the right panel setup):

void AudioAnalysisWidget::initializeUI()
{
    // ... existing code to create main layout and panels ...

    // Example: Add chart to right panel (adjust layout as needed)
    m_syncChartWidget = new AudioVideoSyncChartWidget(this);
    m_syncChartWidget->setMinimumHeight(250);  // Optional: set minimum size

    // Add to your layout structure
    // For example, if you have a right panel with vertical layout:
    // m_rightPanelLayout->addWidget(m_syncChartWidget, 1);  // Take proportional space
    // Or if in center panel:
    // m_syncStatusContainer->layout()->addWidget(m_syncChartWidget);

    // ... rest of existing initialization code ...
}


// ============================================================================
// STEP 3: Update AudioAnalysisWidget::updateHistoricalSamples()
// ============================================================================

// Modify the method to include chart updates:

void AudioAnalysisWidget::updateHistoricalSamples(const QVector<AudioVideoSyncSample>& samples)
{
    m_historicalSamples = samples;

    // Update the chart with historical data
    if (m_syncChartWidget) {
        m_syncChartWidget->updateSyncHistory(samples);
    }

    // ... rest of existing code ...
}


// ============================================================================
// STEP 4: Update AudioAnalysisWidget::setSyncMetrics()
// ============================================================================

// Modify the method to include chart updates:

void AudioAnalysisWidget::setSyncMetrics(const AudioVideoSyncMetrics& metrics)
{
    m_currentMetrics = metrics;

    // Update the chart with current metrics
    if (m_syncChartWidget) {
        m_syncChartWidget->setCurrentMetrics(metrics);
    }

    updateSyncStatusPanel();  // Existing call
}


// ============================================================================
// STEP 5: Update AudioAnalysisWidget::clear()
// ============================================================================

// Modify the method to include chart cleanup:

void AudioAnalysisWidget::clear()
{
    m_currentStreamInfo = AudioStreamInfo();
    m_currentMetrics = AudioVideoSyncMetrics();
    m_historicalSamples.clear();

    // Clear the chart
    if (m_syncChartWidget) {
        m_syncChartWidget->clear();
    }

    updateAudioStreamPanel();
    updateSyncStatusPanel();
    updateRecommendationsPanel();
}


// ============================================================================
// OPTIONAL: Add a refresh slot for manual updates
// ============================================================================

// If you want to add a manual refresh button:

void AudioAnalysisWidget::onRefreshClicked()
{
    // Refresh all displays
    updateAudioStreamPanel();
    updateSyncStatusPanel();
    updateRecommendationsPanel();

    // Optionally refresh chart if you have access to latest data
    if (!m_historicalSamples.isEmpty()) {
        if (m_syncChartWidget) {
            m_syncChartWidget->updateSyncHistory(m_historicalSamples);
        }
    }
}


// ============================================================================
// EXAMPLE: Complete minimal integration
// ============================================================================

// Here's what the minimum code changes look like:

// In AudioAnalysisWidget.h:
// --- Add to private section ---
// AudioVideoSyncChartWidget* m_syncChartWidget = nullptr;

// In AudioAnalysisWidget.cpp:
// --- In initializeUI() ---
// m_syncChartWidget = new AudioVideoSyncChartWidget(this);
// layout->addWidget(m_syncChartWidget);

// --- In updateHistoricalSamples() ---
// if (m_syncChartWidget) m_syncChartWidget->updateSyncHistory(samples);

// --- In setSyncMetrics() ---
// if (m_syncChartWidget) m_syncChartWidget->setCurrentMetrics(metrics);

// --- In clear() ---
// if (m_syncChartWidget) m_syncChartWidget->clear();


// ============================================================================
// TROUBLESHOOTING
// ============================================================================

// If you get a linker error about undefined reference:
// - Verify AudioVideoSyncChartWidget.cpp is in CMakeLists.txt
// - Rebuild CMake project (delete build directory and reconfigure)
// - Ensure Q_OBJECT macro is present in class declaration (it is)

// If the chart doesn't appear:
// - Verify you're adding it to a layout with layout->addWidget()
// - Check that the parent widget has a layout
// - Ensure the parent widget is visible and has size > 0
// - Call show() on parent if needed

// If chart doesn't update:
// - Verify updateSyncHistory() is being called with non-empty samples
// - Check that m_syncChartWidget is not null (nullptr check)
// - Ensure AudioVideoSyncSample data is valid (timestampMs > 0, etc.)
// - Verify setCurrentMetrics() is called after updateSyncHistory()

// If theme changes don't apply:
// - Verify ThemeManager is initialized before creating chart
// - Check that setMode() is being called on ThemeManager
// - Rebuild if you changed DesignTokens

// If performance is slow:
// - Reduce update frequency (call less often than needed)
// - Limit number of samples passed (keep <= 100)
// - Check CPU usage while updating
// - Profile with a debugger to find bottleneck


// ============================================================================
// TESTING CHECKLIST
// ============================================================================

// After integration, test these scenarios:

// 1. Chart Creation
//    - Application starts without crashing
//    - Chart widget appears in Audio Analysis tab
//    - No console errors

// 2. Chart Rendering
//    - Blue curve appears when you add data
//    - Background zones visible (green, yellow, red)
//    - Grid lines and axes visible
//    - Current marker (red dot) appears

// 3. Real-time Updates
//    - Marker moves smoothly as new metrics arrive
//    - Curve updates without flickering
//    - Tooltip updates with current values
//    - No lag during live stream

// 4. Interactivity
//    - Double-click resets zoom
//    - Can drag to pan the chart
//    - Scroll wheel zooms in/out
//    - Hover shows tooltips

// 5. Theme Support
//    - Toggle between light/dark theme
//    - Background color changes
//    - Text color changes
//    - Zone colors remain visible

// 6. Data Integrity
//    - Old data trimmed when > 100 samples
//    - Negative delays display correctly
//    - Large delays (>500ms) display correctly
//    - Status transitions (Sync->Desync) color-code correctly

// 7. Stability
//    - No memory leaks during extended use
//    - No crashes with empty data
//    - No crashes with invalid data
//    - Graceful recovery from errors


// ============================================================================
// END OF INTEGRATION GUIDE
// ============================================================================
