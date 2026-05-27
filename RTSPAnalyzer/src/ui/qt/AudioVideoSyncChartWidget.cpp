#include "AudioVideoSyncChartWidget.h"
#include "ui/qt/DesignTokens.h"
#include "ui/qt/ThemeManager.h"
#include <QMouseEvent>
#include <QResizeEvent>
#include <QVBoxLayout>
#include <QFont>
#include <cmath>

namespace nccs {

AudioVideoSyncChartWidget::AudioVideoSyncChartWidget(QWidget* parent)
    : QWidget(parent)
{
    // Create layout
    auto layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    // Create QCustomPlot
    m_plot = new QCustomPlot(this);
    layout->addWidget(m_plot);

    // Initialize chart setup
    setupPlot();
    updateTheme();

    // Connect theme changes
    connect(&ThemeManager::instance(), &ThemeManager::modeChanged,
            this, &AudioVideoSyncChartWidget::onThemeModeChanged);

    // Enable mouse interactions
    m_plot->setContextMenuPolicy(Qt::NoContextMenu);
    m_plot->setInteraction(QCP::iRangeDrag, true);
    m_plot->setInteraction(QCP::iRangeZoom, true);

    // Custom mouse event handling for tooltips and double-click
    m_plot->installEventFilter(this);

    setMinimumHeight(250);
}

AudioVideoSyncChartWidget::~AudioVideoSyncChartWidget()
{
}

void AudioVideoSyncChartWidget::setupPlot()
{
    // Configure axes
    m_plot->xAxis->setLabel("Time (s)");
    m_plot->yAxis->setLabel("Delay (ms)");

    // Set axis label fonts
    QFont axisFont = font();
    axisFont.setPointSize(tokens::font::caption);
    m_plot->xAxis->setLabelFont(axisFont);
    m_plot->yAxis->setLabelFont(axisFont);

    // Configure grid
    m_plot->xAxis->grid()->setVisible(true);
    m_plot->yAxis->grid()->setVisible(true);
    m_plot->xAxis->grid()->setSubGridVisible(false);
    m_plot->yAxis->grid()->setSubGridVisible(false);

    // Create the main delay graph
    m_delayGraph = m_plot->addGraph();
    m_delayGraph->setName("Delay");
    m_delayGraph->setLineStyle(QCPGraph::lsLine);
    m_delayGraph->setScatterStyle(QCPScatterStyle::ssNone);
    m_delayGraph->setPen(QPen(QColor(0x21, 0x96, 0xF3), 2)); // Blue: #2196F3
    m_delayGraph->setAntialiasedFill(true);
    m_delayGraph->setAntialiased(true);

    // Create zone backgrounds
    m_syncZone = new QCPItemRect(m_plot);
    m_warnZone = new QCPItemRect(m_plot);
    m_criticalZone = new QCPItemRect(m_plot);

    // Configure sync zone (0-100ms, green)
    m_syncZone->setPen(Qt::NoPen);
    QColor syncColor(0x4C, 0xAF, 0x50); // Green: #4CAF50
    syncColor.setAlpha(ZONE_ALPHA);
    m_syncZone->setBrush(QBrush(syncColor));

    // Configure warn zone (100-300ms, yellow)
    m_warnZone->setPen(Qt::NoPen);
    QColor warnColor(0xFF, 0xC1, 0x07); // Yellow: #FFC107
    warnColor.setAlpha(ZONE_ALPHA);
    m_warnZone->setBrush(QBrush(warnColor));

    // Configure critical zone (>300ms, red)
    m_criticalZone->setPen(Qt::NoPen);
    QColor criticalColor(0xF4, 0x43, 0x36); // Red: #F44336
    criticalColor.setAlpha(ZONE_ALPHA);
    m_criticalZone->setBrush(QBrush(criticalColor));

    // Create current marker (large red dot)
    m_currentMarker = new QCPItemEllipse(m_plot);
    m_currentMarker->setClipToAxisRect(true);
    m_currentMarker->topLeft->setType(QCPItemPosition::ptPlotCoords);
    m_currentMarker->bottomRight->setType(QCPItemPosition::ptPlotCoords);
    m_currentMarker->topLeft->setCoords(0, 0);
    m_currentMarker->bottomRight->setCoords(0, 0);
    m_currentMarker->setPen(QPen(QColor(0xF4, 0x43, 0x36), 2)); // Red border
    m_currentMarker->setBrush(QBrush(QColor(0xF4, 0x43, 0x36))); // Red fill

    // Create current label tooltip
    m_currentLabel = new QCPItemText(m_plot);
    m_currentLabel->setFont(QFont(tokens::font::family, tokens::font::caption));
    m_currentLabel->position->setType(QCPItemPosition::ptPlotCoords);
    m_currentLabel->setVisible(false);

    // Set initial axis range
    m_plot->xAxis->setRange(0, 100);
    m_plot->yAxis->setRange(-300, 500);

    // Replot
    m_plot->replot();
}

void AudioVideoSyncChartWidget::updateTheme()
{
    ThemeManager::Mode mode = ThemeManager::instance().mode();
    bool isDark = (mode == ThemeManager::Mode::Dark);

    // Select color palette
    const auto& textColor = isDark ? tokens::darkColor::textPrimary : tokens::color::textPrimary;
    const auto& gridColor = isDark ? tokens::darkColor::strokeDefault : tokens::color::strokeDefault;
    const auto& bgColor = isDark ? tokens::darkColor::surfaceBase : tokens::color::surfaceBase;

    // Apply text colors
    QColor textCol(textColor);
    m_plot->xAxis->setLabelColor(textCol);
    m_plot->yAxis->setLabelColor(textCol);
    m_plot->xAxis->setTickLabelColor(textCol);
    m_plot->yAxis->setTickLabelColor(textCol);

    // Apply grid color
    QColor gridCol(gridColor);
    m_plot->xAxis->grid()->setPen(QPen(gridCol, 0.5));
    m_plot->yAxis->grid()->setPen(QPen(gridCol, 0.5));

    // Apply background
    QColor bgCol(bgColor);
    m_plot->setBackground(QBrush(bgCol));

    // Update zones with new theme alpha
    QColor syncColor(0x4C, 0xAF, 0x50);
    syncColor.setAlpha(ZONE_ALPHA);
    m_syncZone->setBrush(QBrush(syncColor));

    QColor warnColor(0xFF, 0xC1, 0x07);
    warnColor.setAlpha(ZONE_ALPHA);
    m_warnZone->setBrush(QBrush(warnColor));

    QColor criticalColor(0xF4, 0x43, 0x36);
    criticalColor.setAlpha(ZONE_ALPHA);
    m_criticalZone->setBrush(QBrush(criticalColor));

    m_plot->replot();
}

void AudioVideoSyncChartWidget::updateZones()
{
    if (m_plot->yAxis->range().size() <= 0) {
        return;
    }

    double yMin = m_plot->yAxis->range().lower;
    double yMax = m_plot->yAxis->range().upper;

    // Sync zone: 0-100ms (green)
    m_syncZone->topLeft->setCoords(m_plot->xAxis->range().lower, 100);
    m_syncZone->bottomRight->setCoords(m_plot->xAxis->range().upper, 0);

    // Warn zone: 100-300ms (yellow)
    m_warnZone->topLeft->setCoords(m_plot->xAxis->range().lower, 300);
    m_warnZone->bottomRight->setCoords(m_plot->xAxis->range().upper, 100);

    // Critical zone: >300ms (red)
    m_criticalZone->topLeft->setCoords(m_plot->xAxis->range().lower, yMax);
    m_criticalZone->bottomRight->setCoords(m_plot->xAxis->range().upper, 300);

    // Also handle negative delays (audio leads video)
    if (yMin < 0) {
        m_syncZone->topLeft->setCoords(m_plot->xAxis->range().lower, 0);
        m_syncZone->bottomRight->setCoords(m_plot->xAxis->range().upper, yMin);
    }
}

void AudioVideoSyncChartWidget::updateCurrentMarker()
{
    if (m_samples.isEmpty()) {
        m_currentMarker->setVisible(false);
        m_currentLabel->setVisible(false);
        return;
    }

    // Get the latest sample
    double timeX = m_timeAxis.isEmpty()
        ? 0.0
        : m_timeAxis.last();
    double delayY = m_samples.last().delayMs;

    const double xRadius = qMax(0.02, m_plot->xAxis->range().size() * 0.01);
    const double yRadius = qMax(4.0, m_plot->yAxis->range().size() * 0.02);

    m_currentMarker->topLeft->setCoords(timeX - xRadius, delayY + yRadius);
    m_currentMarker->bottomRight->setCoords(timeX + xRadius, delayY - yRadius);
    m_currentMarker->setVisible(true);

    // Update label
    QString labelText = formatTooltip(m_currentMetrics.videoToAudioDelayMs,
                                       m_currentMetrics.status);
    m_currentLabel->setText(labelText);
    m_currentLabel->position->setCoords(timeX + xRadius * 1.5, delayY + yRadius * 1.5);
    m_currentLabel->setVisible(true);
    const bool isDark = ThemeManager::instance().mode() == ThemeManager::Mode::Dark;
    m_currentLabel->setColor(QColor(isDark ? tokens::darkColor::textPrimary
                                           : tokens::color::textPrimary));
}

QPair<double, double> AudioVideoSyncChartWidget::calculateYAxisBounds(double minVal, double maxVal) const
{
    double range = maxVal - minVal;

    // Ensure minimum range
    if (range < 50) {
        range = 50;
        double mid = (minVal + maxVal) / 2;
        minVal = mid - 25;
        maxVal = mid + 25;
    }

    // Add padding
    double padding = range * PADDING_RATIO;
    return {minVal - padding, maxVal + padding};
}

QString AudioVideoSyncChartWidget::formatTooltip(double delayMs, SyncStatus status) const
{
    QString statusStr;
    switch (status) {
        case SyncStatus::SYNCHRONIZED:
            statusStr = "Synchronized";
            break;
        case SyncStatus::MILD_DESYNC:
            statusStr = "Mild Desync";
            break;
        case SyncStatus::SEVERE_DESYNC:
            statusStr = "Severe Desync";
            break;
        case SyncStatus::AUDIO_ONLY:
            statusStr = "Audio Only";
            break;
        case SyncStatus::VIDEO_ONLY:
            statusStr = "Video Only";
            break;
        default:
            statusStr = "Waiting";
    }

    return QString("Delay: %1 ms\nStatus: %2").arg(delayMs, 0, 'f', 1).arg(statusStr);
}

QColor AudioVideoSyncChartWidget::colorForStatus(SyncStatus status) const
{
    switch (status) {
        case SyncStatus::SYNCHRONIZED:
            return QColor(0x4C, 0xAF, 0x50); // Green
        case SyncStatus::MILD_DESYNC:
            return QColor(0xFF, 0xC1, 0x07); // Yellow
        case SyncStatus::SEVERE_DESYNC:
            return QColor(0xF4, 0x43, 0x36); // Red
        default:
            return QColor(0x75, 0x75, 0x75); // Gray
    }
}

void AudioVideoSyncChartWidget::updateSyncHistory(const QVector<AudioVideoSyncSample>& samples)
{
    m_samples = samples;

    // Keep only the latest MAX_SAMPLES
    if (m_samples.size() > MAX_SAMPLES) {
        m_samples = m_samples.mid(m_samples.size() - MAX_SAMPLES);
    }

    // Clear and rebuild data vectors
    m_timeAxis.clear();
    m_delayValues.clear();

    if (m_samples.isEmpty()) {
        m_delayGraph->data()->clear();
        m_plot->replot();
        return;
    }

    // Build time and delay arrays
    qint64 startTime = m_samples.first().timestampMs;
    double minDelay = std::numeric_limits<double>::max();
    double maxDelay = std::numeric_limits<double>::lowest();

    for (const auto& sample : m_samples) {
        double timeInSec = (sample.timestampMs - startTime) / 1000.0;
        m_timeAxis.append(timeInSec);
        m_delayValues.append(sample.delayMs);

        minDelay = std::min(minDelay, sample.delayMs);
        maxDelay = std::max(maxDelay, sample.delayMs);
    }

    // Update graph data
    m_delayGraph->setData(m_timeAxis, m_delayValues);

    // Auto-scale axes
    double endTime = m_timeAxis.last();
    m_plot->xAxis->setRange(0, std::max(endTime, 1.0) * 1.1); // 10% margin

    auto bounds = calculateYAxisBounds(minDelay, maxDelay);
    m_maxYValue = bounds.second;
    m_plot->yAxis->setRange(bounds.first, bounds.second);

    // Update zones
    updateZones();

    // Update current marker
    updateCurrentMarker();

    // Replot
    m_plot->replot();
}

void AudioVideoSyncChartWidget::setCurrentMetrics(const AudioVideoSyncMetrics& metrics)
{
    m_currentMetrics = metrics;
    if (!m_samples.isEmpty()) {
        updateCurrentMarker();
        m_plot->replot();
    }
}

void AudioVideoSyncChartWidget::clear()
{
    m_samples.clear();
    m_timeAxis.clear();
    m_delayValues.clear();
    m_delayGraph->data()->clear();
    m_currentMarker->setVisible(false);
    m_currentLabel->setVisible(false);
    m_plot->xAxis->setRange(0, 100);
    m_plot->yAxis->setRange(-300, 500);
    updateZones();
    m_plot->replot();
}

void AudioVideoSyncChartWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (m_plot) {
        updateZones();
        m_plot->replot();
    }
}

void AudioVideoSyncChartWidget::onThemeModeChanged(ThemeManager::Mode mode)
{
    updateTheme();
}

void AudioVideoSyncChartWidget::onMouseMove(QMouseEvent* event)
{
    if (!m_delayGraph || m_samples.isEmpty()) {
        return;
    }

    // Convert pixel position to plot coordinates
    double xPos = m_plot->xAxis->pixelToCoord(event->pos().x());

    // Find the nearest sample
    int nearestIdx = -1;
    double minDist = std::numeric_limits<double>::max();

    for (int i = 0; i < m_timeAxis.size(); ++i) {
        double dist = std::abs(m_timeAxis[i] - xPos);
        if (dist < minDist) {
            minDist = dist;
            nearestIdx = i;
        }
    }

    if (nearestIdx >= 0 && nearestIdx < m_samples.size()) {
        const auto& sample = m_samples[nearestIdx];
        QString tooltip = formatTooltip(sample.delayMs, sample.status);
        m_plot->setToolTip(tooltip);
    }
}

} // namespace nccs
