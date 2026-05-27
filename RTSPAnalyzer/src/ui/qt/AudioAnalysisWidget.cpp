#include "AudioAnalysisWidget.h"

#include <QHeaderView>
#include <QGridLayout>

#include "AudioVideoSyncChartWidget.h"
#include "AudioWaveformWidget.h"
#include "DesignTokens.h"
#include "ThemeManager.h"

namespace nccs {

namespace {

QString formatNumber(long long value)
{
    return QString::number(value);
}

QString formatBitrate(int kbps)
{
    if (kbps < 1000) {
        return QString::number(kbps) + " kbps";
    }
    return QString::number(kbps / 1000.0, 'f', 1) + " Mbps";
}

QString formatPercentage(double pct)
{
    return QString::number(pct, 'f', 1) + "%";
}

} // namespace

AudioAnalysisWidget::AudioAnalysisWidget(QWidget* parent)
    : QWidget(parent)
{
    initializeUI();
    applyTheme();

    connect(&ThemeManager::instance(), &ThemeManager::modeChanged,
            this, &AudioAnalysisWidget::applyTheme);
}

AudioAnalysisWidget::~AudioAnalysisWidget() = default;

void AudioAnalysisWidget::initializeUI()
{
    m_mainLayout = new QVBoxLayout(this);
    m_mainLayout->setContentsMargins(0, 0, 0, 0);
    m_mainLayout->setSpacing(0);

    // Scroll area wrapping all content
    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setFrameShape(QFrame::NoFrame);
    m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);

    m_contentWidget = new QWidget();
    auto* contentLayout = new QVBoxLayout(m_contentWidget);
    contentLayout->setContentsMargins(tokens::space::lg, tokens::space::lg,
                                      tokens::space::lg, tokens::space::lg);
    contentLayout->setSpacing(tokens::space::lg);

    // --- Primary view: A/V Sync Timeline ---
    m_syncChartContainer = new QFrame(m_contentWidget);
    m_syncChartContainer->setFrameShape(QFrame::StyledPanel);
    m_syncChartContainer->setFrameShadow(QFrame::Plain);
    m_syncChartContainer->setObjectName("syncChartContainer");

    auto* syncChartLayout = new QVBoxLayout(m_syncChartContainer);
    syncChartLayout->setContentsMargins(tokens::space::md, tokens::space::md,
                                        tokens::space::md, tokens::space::md);
    syncChartLayout->setSpacing(tokens::space::sm);

    auto* syncChartTitle = new QLabel("A/V Sync Timeline", m_contentWidget);
    syncChartTitle->setStyleSheet(QString("font-size: %1px; font-weight: 600;")
                                      .arg(tokens::font::subtitle));
    syncChartLayout->addWidget(syncChartTitle);

    auto* syncChartHint = new QLabel("Primary view for current alignment and delay trend.", m_contentWidget);
    syncChartHint->setWordWrap(true);
    syncChartHint->setStyleSheet(QString("font-size: %1px; color: #6b7280;")
                                     .arg(tokens::font::caption));
    syncChartLayout->addWidget(syncChartHint);

    m_syncChartWidget = new AudioVideoSyncChartWidget(m_contentWidget);
    m_syncChartWidget->setMinimumHeight(200);
    syncChartLayout->addWidget(m_syncChartWidget, 1);

    m_syncVisualizationSummaryLabel = new QLabel("Waiting for synchronized A/V samples.", m_contentWidget);
    m_syncVisualizationSummaryLabel->setWordWrap(true);
    m_syncVisualizationSummaryLabel->setStyleSheet(QString("font-size: %1px;")
                                                       .arg(tokens::font::caption));
    syncChartLayout->addWidget(m_syncVisualizationSummaryLabel);

    contentLayout->addWidget(m_syncChartContainer);

    // --- Auxiliary view: Audio Waveform ---
    m_waveformContainer = new QFrame(m_contentWidget);
    m_waveformContainer->setFrameShape(QFrame::StyledPanel);
    m_waveformContainer->setFrameShadow(QFrame::Plain);
    m_waveformContainer->setObjectName("waveformContainer");

    auto* waveformLayout = new QVBoxLayout(m_waveformContainer);
    waveformLayout->setContentsMargins(tokens::space::md, tokens::space::md,
                                       tokens::space::md, tokens::space::md);
    waveformLayout->setSpacing(tokens::space::sm);

    auto* waveformTitle = new QLabel("Audio Waveform", m_contentWidget);
    waveformTitle->setStyleSheet(QString("font-size: %1px; font-weight: 600;")
                                     .arg(tokens::font::subtitle));
    waveformLayout->addWidget(waveformTitle);

    auto* waveformHint = new QLabel("Auxiliary view for continuity, silence, and burst anomalies.", m_contentWidget);
    waveformHint->setWordWrap(true);
    waveformHint->setStyleSheet(QString("font-size: %1px; color: #6b7280;")
                                    .arg(tokens::font::caption));
    waveformLayout->addWidget(waveformHint);

    m_waveformWidget = new AudioWaveformWidget(m_contentWidget);
    m_waveformWidget->setDisplayMode(AudioWaveformWidget::DisplayMode::Waveform);
    m_waveformWidget->setMinimumHeight(250);
    waveformLayout->addWidget(m_waveformWidget, 1);

    m_waveformSummaryLabel = new QLabel("Waiting for PCM samples. Waveform window: latest 1.0 s.", m_contentWidget);
    m_waveformSummaryLabel->setWordWrap(true);
    m_waveformSummaryLabel->setStyleSheet(QString("font-size: %1px;")
                                              .arg(tokens::font::caption));
    waveformLayout->addWidget(m_waveformSummaryLabel);

    contentLayout->addWidget(m_waveformContainer);

    // --- Detail panels in horizontal row ---
    auto* detailsLayout = new QHBoxLayout();
    detailsLayout->setSpacing(tokens::space::lg);

    m_streamInfoContainer = new QFrame(m_contentWidget);
    m_streamInfoContainer->setFrameShape(QFrame::StyledPanel);
    m_streamInfoContainer->setFrameShadow(QFrame::Plain);
    m_streamInfoContainer->setObjectName("streamInfoContainer");

    auto* leftLayout = new QVBoxLayout(m_streamInfoContainer);
    leftLayout->setContentsMargins(tokens::space::md, tokens::space::md,
                                   tokens::space::md, tokens::space::md);
    leftLayout->setSpacing(tokens::space::sm);

    auto* leftTitle = new QLabel("Audio Stream Info", m_contentWidget);
    leftTitle->setStyleSheet(QString("font-size: %1px; font-weight: 600;")
                                 .arg(tokens::font::subtitle));
    leftLayout->addWidget(leftTitle);

    m_streamInfoTable = new QTableWidget(m_contentWidget);
    m_streamInfoTable->setColumnCount(2);
    m_streamInfoTable->setHorizontalHeaderLabels({"Property", "Value"});
    m_streamInfoTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_streamInfoTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_streamInfoTable->verticalHeader()->setVisible(false);
    m_streamInfoTable->horizontalHeader()->setStretchLastSection(true);
    m_streamInfoTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_streamInfoTable->setMaximumHeight(300);
    m_streamInfoTable->setStyleSheet("QTableWidget { gridline-color: #e5e7eb; }\n"
                                     "QTableWidget::item { padding: 4px; }");
    leftLayout->addWidget(m_streamInfoTable, 1);
    leftLayout->addStretch();
    detailsLayout->addWidget(m_streamInfoContainer, 1);

    m_syncStatusContainer = new QFrame(m_contentWidget);
    m_syncStatusContainer->setFrameShape(QFrame::StyledPanel);
    m_syncStatusContainer->setFrameShadow(QFrame::Plain);
    m_syncStatusContainer->setObjectName("syncStatusContainer");

    auto* centerLayout = new QVBoxLayout(m_syncStatusContainer);
    centerLayout->setContentsMargins(tokens::space::md, tokens::space::md,
                                     tokens::space::md, tokens::space::md);
    centerLayout->setSpacing(tokens::space::md);

    auto* centerTitle = new QLabel("Sync Status", m_contentWidget);
    centerTitle->setStyleSheet(QString("font-size: %1px; font-weight: 600;")
                                   .arg(tokens::font::subtitle));
    centerLayout->addWidget(centerTitle);

    m_delayValueLabel = new QLabel("-- ms", m_contentWidget);
    m_delayValueLabel->setStyleSheet(QString("font-size: %1px; font-weight: bold; color: #6b7280;")
                                         .arg(tokens::font::hero));
    m_delayValueLabel->setAlignment(Qt::AlignCenter);
    centerLayout->addWidget(m_delayValueLabel);

    m_statusBadgeLabel = new QLabel("WAITING_FOR_DATA", m_contentWidget);
    m_statusBadgeLabel->setAlignment(Qt::AlignCenter);
    m_statusBadgeLabel->setStyleSheet(QString("font-size: %1px; font-weight: 600; "
                                              "padding: 6px 12px; border-radius: 4px;")
                                          .arg(tokens::font::body));
    centerLayout->addWidget(m_statusBadgeLabel);

    auto* bufferTitle = new QLabel("Buffer Fill", m_contentWidget);
    bufferTitle->setStyleSheet(QString("font-size: %1px; font-weight: 500;")
                                   .arg(tokens::font::body));
    centerLayout->addWidget(bufferTitle);

    auto* bufferLayout = new QGridLayout();
    bufferLayout->setSpacing(tokens::space::sm);

    auto* audioBufferLabel = new QLabel("Audio:", m_contentWidget);
    m_audioBufferLabel = new QLabel("0%", m_contentWidget);
    bufferLayout->addWidget(audioBufferLabel, 0, 0);
    bufferLayout->addWidget(m_audioBufferLabel, 0, 1);

    auto* videoBufferLabel = new QLabel("Video:", m_contentWidget);
    m_videoBufferLabel = new QLabel("0%", m_contentWidget);
    bufferLayout->addWidget(videoBufferLabel, 1, 0);
    bufferLayout->addWidget(m_videoBufferLabel, 1, 1);

    centerLayout->addLayout(bufferLayout);
    centerLayout->addStretch();
    detailsLayout->addWidget(m_syncStatusContainer, 1);

    m_recommendationsContainer = new QFrame(m_contentWidget);
    m_recommendationsContainer->setFrameShape(QFrame::StyledPanel);
    m_recommendationsContainer->setFrameShadow(QFrame::Plain);
    m_recommendationsContainer->setObjectName("recommendationsContainer");

    auto* rightLayout = new QVBoxLayout(m_recommendationsContainer);
    rightLayout->setContentsMargins(tokens::space::md, tokens::space::md,
                                    tokens::space::md, tokens::space::md);
    rightLayout->setSpacing(tokens::space::sm);

    auto* rightTitle = new QLabel("Recommendations", m_contentWidget);
    rightTitle->setStyleSheet(QString("font-size: %1px; font-weight: 600;")
                                  .arg(tokens::font::subtitle));
    rightLayout->addWidget(rightTitle);

    auto* primaryLabel = new QLabel("Primary Issue:", m_contentWidget);
    primaryLabel->setStyleSheet(QString("font-size: %1px; font-weight: 500;")
                                    .arg(tokens::font::body));
    rightLayout->addWidget(primaryLabel);

    m_primaryIssueLabel = new QLabel("No issues detected", m_contentWidget);
    m_primaryIssueLabel->setWordWrap(true);
    m_primaryIssueLabel->setStyleSheet(QString("font-size: %1px; color: #10b981;")
                                           .arg(tokens::font::body));
    rightLayout->addWidget(m_primaryIssueLabel);

    auto* secondaryLabel = new QLabel("Secondary Issues:", m_contentWidget);
    secondaryLabel->setStyleSheet(QString("font-size: %1px; font-weight: 500;")
                                      .arg(tokens::font::body));
    rightLayout->addWidget(secondaryLabel);

    m_secondaryIssuesTable = new QTableWidget(m_contentWidget);
    m_secondaryIssuesTable->setColumnCount(1);
    m_secondaryIssuesTable->setHorizontalHeaderLabels({"Issue"});
    m_secondaryIssuesTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_secondaryIssuesTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_secondaryIssuesTable->verticalHeader()->setVisible(false);
    m_secondaryIssuesTable->horizontalHeader()->setStretchLastSection(true);
    m_secondaryIssuesTable->setMaximumHeight(150);
    m_secondaryIssuesTable->setStyleSheet("QTableWidget { gridline-color: #e5e7eb; }\n"
                                          "QTableWidget::item { padding: 4px; }");
    rightLayout->addWidget(m_secondaryIssuesTable);

    auto* actionsLabel = new QLabel("Suggested Actions:", m_contentWidget);
    actionsLabel->setStyleSheet(QString("font-size: %1px; font-weight: 500;")
                                    .arg(tokens::font::body));
    rightLayout->addWidget(actionsLabel);

    m_suggestedActionsLabel = new QLabel(
        "- Monitor sync trend and current A/V delay\n"
        "- Inspect waveform continuity or silence gaps\n"
        "- Verify source timing if delay keeps drifting",
        m_contentWidget);
    m_suggestedActionsLabel->setWordWrap(true);
    m_suggestedActionsLabel->setStyleSheet(QString("font-size: %1px;")
                                               .arg(tokens::font::body));
    rightLayout->addWidget(m_suggestedActionsLabel);
    rightLayout->addStretch();
    detailsLayout->addWidget(m_recommendationsContainer, 1);

    detailsLayout->setStretch(0, 1);
    detailsLayout->setStretch(1, 1);
    detailsLayout->setStretch(2, 1);
    contentLayout->addLayout(detailsLayout);

    m_scrollArea->setWidget(m_contentWidget);
    m_mainLayout->addWidget(m_scrollArea);
}

void AudioAnalysisWidget::applyTheme()
{
    const bool isDark = ThemeManager::instance().mode() == ThemeManager::Mode::Dark;
    const auto& border = isDark ? tokens::darkColor::strokeDefault
                                : tokens::color::strokeDefault;

    QString panelStyle = QString(
        "QFrame#streamInfoContainer, QFrame#syncStatusContainer, "
        "QFrame#recommendationsContainer, QFrame#syncChartContainer, "
        "QFrame#waveformContainer {"
        "  background-color: %1;"
        "  border: 1px solid %2;"
        "  border-radius: %3px;"
        "}")
                            .arg(isDark ? tokens::darkColor::surfaceCard
                                        : tokens::color::surfaceCard)
                            .arg(border)
                            .arg(tokens::radius::md);

    setStyleSheet(panelStyle);
}

void AudioAnalysisWidget::setAudioStreamInfo(const AudioStreamInfo& info)
{
    m_currentStreamInfo = info;
    updateAudioStreamPanel();
}

void AudioAnalysisWidget::setSyncMetrics(const AudioVideoSyncMetrics& metrics)
{
    m_currentMetrics = metrics;
    updateSyncStatusPanel();
    updateRecommendationsPanel();
    updateSyncVisualization();
}

void AudioAnalysisWidget::updateHistoricalSamples(const QVector<AudioVideoSyncSample>& samples)
{
    m_historicalSamples = samples;
    updateSyncVisualization();
}

void AudioAnalysisWidget::setAudioPcmData(const QByteArray& pcm, int sampleRate, int channels)
{
    if (m_waveformWidget) {
        m_waveformWidget->setPcmData(pcm, sampleRate, channels);
    }
    updateWaveformVisualizationSummary();
}

void AudioAnalysisWidget::clear()
{
    m_currentStreamInfo = AudioStreamInfo();
    m_currentMetrics = AudioVideoSyncMetrics();
    m_historicalSamples.clear();

    if (m_streamInfoTable) {
        m_streamInfoTable->setRowCount(0);
    }
    if (m_secondaryIssuesTable) {
        m_secondaryIssuesTable->setRowCount(0);
    }
    if (m_delayValueLabel) {
        m_delayValueLabel->setText("-- ms");
    }
    if (m_statusBadgeLabel) {
        m_statusBadgeLabel->setText("WAITING_FOR_DATA");
    }
    if (m_audioBufferLabel) {
        m_audioBufferLabel->setText("0%");
    }
    if (m_videoBufferLabel) {
        m_videoBufferLabel->setText("0%");
    }
    if (m_primaryIssueLabel) {
        m_primaryIssueLabel->setText("No issues detected");
    }
    if (m_syncChartWidget) {
        m_syncChartWidget->clear();
    }
    if (m_waveformWidget) {
        m_waveformWidget->clear();
    }
    if (m_syncVisualizationSummaryLabel) {
        m_syncVisualizationSummaryLabel->setText("Waiting for synchronized A/V samples.");
    }
    if (m_waveformSummaryLabel) {
        m_waveformSummaryLabel->setText("Waiting for PCM samples. Waveform window: latest 1.0 s.");
    }
}

void AudioAnalysisWidget::updateAudioStreamPanel()
{
    if (!m_streamInfoTable) {
        return;
    }

    m_streamInfoTable->setRowCount(0);

    auto addRow = [this](const QString& property, const QString& value) {
        const int row = m_streamInfoTable->rowCount();
        m_streamInfoTable->insertRow(row);

        auto* propItem = new QTableWidgetItem(property);
        propItem->setFlags(propItem->flags() & ~Qt::ItemIsEditable);
        m_streamInfoTable->setItem(row, 0, propItem);

        auto* valueItem = new QTableWidgetItem(value);
        valueItem->setFlags(valueItem->flags() & ~Qt::ItemIsEditable);
        m_streamInfoTable->setItem(row, 1, valueItem);
    };

    addRow("Codec", m_currentStreamInfo.codec.isEmpty() ? "N/A" : m_currentStreamInfo.codec);
    addRow("Sample Rate", m_currentStreamInfo.sampleRate > 0
                              ? QString::number(m_currentStreamInfo.sampleRate) + " Hz"
                              : "N/A");
    addRow("Channels", m_currentStreamInfo.channels > 0
                           ? QString::number(m_currentStreamInfo.channels)
                           : "N/A");
    addRow("Bitrate", m_currentStreamInfo.bitrate > 0
                          ? formatBitrate(m_currentStreamInfo.bitrate)
                          : "N/A");
    addRow("Packets Received", formatNumber(m_currentStreamInfo.packetsReceived));
    addRow("Packets Lost", formatNumber(m_currentStreamInfo.packetsLost));
    addRow("Jitter", QString::number(m_currentStreamInfo.averageJitterMs, 'f', 2) + " ms");
    addRow("Silence Frames", QString::number(m_currentStreamInfo.silenceFrames));
    addRow("Sink Writes", formatNumber(m_currentStreamInfo.sinkWrites));
    addRow("Partial Writes", formatNumber(m_currentStreamInfo.partialWrites));
    addRow("Dropped Bytes", formatNumber(m_currentStreamInfo.droppedBytes));
    addRow("Backpressure Events", formatNumber(m_currentStreamInfo.backpressureEvents));
}

void AudioAnalysisWidget::updateSyncStatusPanel()
{
    if (m_delayValueLabel) {
        m_delayValueLabel->setText(QString::number(qAbs(m_currentMetrics.videoToAudioDelayMs), 'f', 1) + " ms");
    }

    if (m_statusBadgeLabel) {
        m_statusBadgeLabel->setText(statusText(m_currentMetrics.status));
        const QString bgColor = colorForStatus(m_currentMetrics.status);
        m_statusBadgeLabel->setStyleSheet(
            QString("background-color: %1; color: white; "
                    "font-size: %2px; font-weight: 600; "
                    "padding: 6px 12px; border-radius: 4px;")
                .arg(bgColor)
                .arg(tokens::font::body));
    }

    if (m_audioBufferLabel) {
        m_audioBufferLabel->setText(formatPercentage(m_currentMetrics.audioBufferFillPct));
    }
    if (m_videoBufferLabel) {
        m_videoBufferLabel->setText(formatPercentage(m_currentMetrics.videoBufferFillPct));
    }
}

void AudioAnalysisWidget::updateRecommendationsPanel()
{
    if (m_primaryIssueLabel) {
        if (m_currentMetrics.primaryIssue.isEmpty()) {
            m_primaryIssueLabel->setText("No issues detected");
            m_primaryIssueLabel->setStyleSheet(
                QString("font-size: %1px; color: %2;")
                    .arg(tokens::font::body)
                    .arg(tokens::color::success));
        } else {
            m_primaryIssueLabel->setText(m_currentMetrics.primaryIssue);
            QString issueColor = tokens::color::textPrimary;
            switch (m_currentMetrics.status) {
            case SyncStatus::SEVERE_DESYNC:
                issueColor = tokens::color::danger;
                break;
            case SyncStatus::MILD_DESYNC:
                issueColor = tokens::color::warning;
                break;
            default:
                break;
            }
            m_primaryIssueLabel->setStyleSheet(
                QString("font-size: %1px; color: %2;")
                    .arg(tokens::font::body)
                    .arg(issueColor));
        }
    }

    if (!m_secondaryIssuesTable) {
        return;
    }

    m_secondaryIssuesTable->setRowCount(0);
    for (const QString& issue : m_currentMetrics.secondaryIssues) {
        const int row = m_secondaryIssuesTable->rowCount();
        m_secondaryIssuesTable->insertRow(row);

        auto* item = new QTableWidgetItem(issue);
        item->setFlags(item->flags() & ~Qt::ItemIsEditable);
        m_secondaryIssuesTable->setItem(row, 0, item);
    }
}

void AudioAnalysisWidget::updateSyncVisualization()
{
    if (m_syncChartWidget) {
        m_syncChartWidget->updateSyncHistory(m_historicalSamples);
        m_syncChartWidget->setCurrentMetrics(m_currentMetrics);
    }

    if (!m_syncVisualizationSummaryLabel) {
        return;
    }

    if (m_historicalSamples.isEmpty()) {
        m_syncVisualizationSummaryLabel->setText("Waiting for synchronized A/V samples.");
        return;
    }

    const double currentDelay = m_currentMetrics.videoToAudioDelayMs;
    const QString direction = currentDelay >= 0.0 ? "video leads audio" : "audio leads video";
    m_syncVisualizationSummaryLabel->setText(
        QString("Current delay: %1 ms, %2. Trend window: %3 samples.")
            .arg(QString::number(qAbs(currentDelay), 'f', 1),
                 direction,
                 QString::number(m_historicalSamples.size())));
}

void AudioAnalysisWidget::updateWaveformVisualizationSummary()
{
    if (!m_waveformSummaryLabel) {
        return;
    }

    if (!m_waveformWidget || m_waveformWidget->sampleRate() <= 0 || m_waveformWidget->channels() <= 0) {
        m_waveformSummaryLabel->setText("Waiting for PCM samples. Waveform window: latest 1.0 s.");
        return;
    }

    const double visibleSeconds = qMin(m_waveformWidget->duration(), 1.0);
    m_waveformSummaryLabel->setText(
        QString("PCM source active. Waveform window: latest %1 s at %2 Hz, %3 ch.")
            .arg(QString::number(visibleSeconds, 'f', 1))
            .arg(QString::number(m_waveformWidget->sampleRate()))
            .arg(QString::number(m_waveformWidget->channels())));
}

QString AudioAnalysisWidget::colorForStatus(SyncStatus status) const
{
    switch (status) {
    case SyncStatus::SYNCHRONIZED:
        return tokens::color::success;
    case SyncStatus::MILD_DESYNC:
        return tokens::color::warning;
    case SyncStatus::SEVERE_DESYNC:
        return tokens::color::danger;
    case SyncStatus::WAITING_FOR_DATA:
    case SyncStatus::AUDIO_ONLY:
    case SyncStatus::VIDEO_ONLY:
    default:
        return "#9ca3af";
    }
}

QString AudioAnalysisWidget::statusText(SyncStatus status) const
{
    switch (status) {
    case SyncStatus::WAITING_FOR_DATA:
        return "WAITING_FOR_DATA";
    case SyncStatus::SYNCHRONIZED:
        return "SYNCHRONIZED";
    case SyncStatus::MILD_DESYNC:
        return "MILD_DESYNC";
    case SyncStatus::SEVERE_DESYNC:
        return "SEVERE_DESYNC";
    case SyncStatus::AUDIO_ONLY:
        return "AUDIO_ONLY";
    case SyncStatus::VIDEO_ONLY:
        return "VIDEO_ONLY";
    default:
        return "UNKNOWN";
    }
}

} // namespace nccs
