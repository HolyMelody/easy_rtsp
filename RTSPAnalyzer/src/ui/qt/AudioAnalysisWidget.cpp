#include "AudioAnalysisWidget.h"

#include <QApplication>
#include <QHeaderView>
#include <QScrollArea>
#include <QSplitter>
#include <QFrame>
#include <QGroupBox>
#include <QGridLayout>

#include "DesignTokens.h"
#include "ThemeManager.h"

namespace nccs {

namespace {

// Helper to format large numbers with thousand separators
QString formatNumber(long long value)
{
    return QString::number(value);
}

// Helper to format byte sizes
QString formatByteSize(long long bytes)
{
    if (bytes < 1024)
        return QString::number(bytes) + " B";
    else if (bytes < 1024 * 1024)
        return QString::number(bytes / 1024.0, 'f', 1) + " KB";
    else
        return QString::number(bytes / (1024.0 * 1024.0), 'f', 1) + " MB";
}

// Helper to format bitrate
QString formatBitrate(int kbps)
{
    if (kbps < 1000)
        return QString::number(kbps) + " kbps";
    else
        return QString::number(kbps / 1000.0, 'f', 1) + " Mbps";
}

// Helper to format percentage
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

    // Connect theme manager for dynamic updates
    connect(&ThemeManager::instance(), &ThemeManager::modeChanged,
            this, &AudioAnalysisWidget::applyTheme);
}

AudioAnalysisWidget::~AudioAnalysisWidget()
{
}

void AudioAnalysisWidget::initializeUI()
{
    // Main layout
    m_mainLayout = new QHBoxLayout(this);
    m_mainLayout->setContentsMargins(tokens::space::lg, tokens::space::lg,
                                     tokens::space::lg, tokens::space::lg);
    m_mainLayout->setSpacing(tokens::space::lg);

    // ===== LEFT PANEL: Audio Stream Info =====
    m_streamInfoContainer = new QFrame(this);
    m_streamInfoContainer->setFrameShape(QFrame::StyledPanel);
    m_streamInfoContainer->setFrameShadow(QFrame::Plain);
    m_streamInfoContainer->setObjectName("streamInfoContainer");

    QVBoxLayout* leftLayout = new QVBoxLayout(m_streamInfoContainer);
    leftLayout->setContentsMargins(tokens::space::md, tokens::space::md,
                                   tokens::space::md, tokens::space::md);
    leftLayout->setSpacing(tokens::space::sm);

    QLabel* leftTitle = new QLabel("Audio Stream Info", this);
    leftTitle->setStyleSheet(QString("font-size: %1px; font-weight: 600;")
                                 .arg(tokens::font::subtitle));
    leftLayout->addWidget(leftTitle);

    m_streamInfoTable = new QTableWidget(this);
    m_streamInfoTable->setColumnCount(2);
    m_streamInfoTable->setHorizontalHeaderLabels({"Property", "Value"});
    m_streamInfoTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_streamInfoTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_streamInfoTable->verticalHeader()->setVisible(false);
    m_streamInfoTable->horizontalHeader()->setStretchLastSection(true);
    m_streamInfoTable->horizontalHeader()->setSectionResizeMode(
        0, QHeaderView::ResizeToContents);
    m_streamInfoTable->setMaximumHeight(300);
    m_streamInfoTable->setStyleSheet("QTableWidget { gridline-color: #e5e7eb; }\n"
                                      "QTableWidget::item { padding: 4px; }");
    leftLayout->addWidget(m_streamInfoTable, 1);
    leftLayout->addStretch();

    m_mainLayout->addWidget(m_streamInfoContainer, 1);

    // ===== CENTER PANEL: Sync Status =====
    m_syncStatusContainer = new QFrame(this);
    m_syncStatusContainer->setFrameShape(QFrame::StyledPanel);
    m_syncStatusContainer->setFrameShadow(QFrame::Plain);
    m_syncStatusContainer->setObjectName("syncStatusContainer");

    QVBoxLayout* centerLayout = new QVBoxLayout(m_syncStatusContainer);
    centerLayout->setContentsMargins(tokens::space::md, tokens::space::md,
                                     tokens::space::md, tokens::space::md);
    centerLayout->setSpacing(tokens::space::md);

    QLabel* centerTitle = new QLabel("Sync Status", this);
    centerTitle->setStyleSheet(QString("font-size: %1px; font-weight: 600;")
                                   .arg(tokens::font::subtitle));
    centerLayout->addWidget(centerTitle);

    // Delay value display (large, prominent)
    m_delayValueLabel = new QLabel("-- ms", this);
    m_delayValueLabel->setStyleSheet(QString("font-size: %1px; font-weight: bold; color: #6b7280;")
                                         .arg(tokens::font::hero));
    m_delayValueLabel->setAlignment(Qt::AlignCenter);
    centerLayout->addWidget(m_delayValueLabel);

    // Status badge
    m_statusBadgeLabel = new QLabel("WAITING_FOR_DATA", this);
    m_statusBadgeLabel->setAlignment(Qt::AlignCenter);
    m_statusBadgeLabel->setStyleSheet(QString("font-size: %1px; font-weight: 600; "
                                               "padding: 6px 12px; border-radius: 4px;")
                                          .arg(tokens::font::body));
    centerLayout->addWidget(m_statusBadgeLabel);

    // Buffer fill indicators
    QLabel* bufferTitle = new QLabel("Buffer Fill", this);
    bufferTitle->setStyleSheet(QString("font-size: %1px; font-weight: 500;")
                                   .arg(tokens::font::body));
    centerLayout->addWidget(bufferTitle);

    QGridLayout* bufferLayout = new QGridLayout();
    bufferLayout->setSpacing(tokens::space::sm);

    QLabel* audioBufferLabel = new QLabel("Audio:", this);
    m_audioBufferLabel = new QLabel("0%", this);
    bufferLayout->addWidget(audioBufferLabel, 0, 0);
    bufferLayout->addWidget(m_audioBufferLabel, 0, 1);

    QLabel* videoBufferLabel = new QLabel("Video:", this);
    m_videoBufferLabel = new QLabel("0%", this);
    bufferLayout->addWidget(videoBufferLabel, 1, 0);
    bufferLayout->addWidget(m_videoBufferLabel, 1, 1);

    centerLayout->addLayout(bufferLayout);
    centerLayout->addStretch();

    m_mainLayout->addWidget(m_syncStatusContainer, 1);

    // ===== RIGHT PANEL: Recommendations =====
    m_recommendationsContainer = new QFrame(this);
    m_recommendationsContainer->setFrameShape(QFrame::StyledPanel);
    m_recommendationsContainer->setFrameShadow(QFrame::Plain);
    m_recommendationsContainer->setObjectName("recommendationsContainer");

    QVBoxLayout* rightLayout = new QVBoxLayout(m_recommendationsContainer);
    rightLayout->setContentsMargins(tokens::space::md, tokens::space::md,
                                    tokens::space::md, tokens::space::md);
    rightLayout->setSpacing(tokens::space::sm);

    QLabel* rightTitle = new QLabel("Recommendations", this);
    rightTitle->setStyleSheet(QString("font-size: %1px; font-weight: 600;")
                                  .arg(tokens::font::subtitle));
    rightLayout->addWidget(rightTitle);

    // Primary issue
    QLabel* primaryLabel = new QLabel("Primary Issue:", this);
    primaryLabel->setStyleSheet(QString("font-size: %1px; font-weight: 500;")
                                    .arg(tokens::font::body));
    rightLayout->addWidget(primaryLabel);

    m_primaryIssueLabel = new QLabel("No issues detected", this);
    m_primaryIssueLabel->setWordWrap(true);
    m_primaryIssueLabel->setStyleSheet(QString("font-size: %1px; color: #10b981;")
                                           .arg(tokens::font::body));
    rightLayout->addWidget(m_primaryIssueLabel);

    // Secondary issues
    QLabel* secondaryLabel = new QLabel("Secondary Issues:", this);
    secondaryLabel->setStyleSheet(QString("font-size: %1px; font-weight: 500;")
                                      .arg(tokens::font::body));
    rightLayout->addWidget(secondaryLabel);

    m_secondaryIssuesTable = new QTableWidget(this);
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

    // Suggested actions
    QLabel* actionsLabel = new QLabel("Suggested Actions:", this);
    actionsLabel->setStyleSheet(QString("font-size: %1px; font-weight: 500;")
                                    .arg(tokens::font::body));
    rightLayout->addWidget(actionsLabel);

    m_suggestedActionsLabel = new QLabel(
        "• Monitor sync metrics over time\n"
        "• Check network stability\n"
        "• Verify codec compatibility",
        this);
    m_suggestedActionsLabel->setWordWrap(true);
    m_suggestedActionsLabel->setStyleSheet(QString("font-size: %1px;")
                                               .arg(tokens::font::body));
    rightLayout->addWidget(m_suggestedActionsLabel);
    rightLayout->addStretch();

    m_mainLayout->addWidget(m_recommendationsContainer, 1);

    // Set stretch factors
    m_mainLayout->setStretch(0, 1);
    m_mainLayout->setStretch(1, 1);
    m_mainLayout->setStretch(2, 1);
}

void AudioAnalysisWidget::applyTheme()
{
    const bool isDark = ThemeManager::instance().mode() == ThemeManager::Mode::Dark;
    const auto& colors = isDark ? tokens::darkColor::surfaceBase : tokens::color::surfaceBase;
    const auto& text = isDark ? tokens::darkColor::textPrimary : tokens::color::textPrimary;
    const auto& border = isDark ? tokens::darkColor::strokeDefault
                                 : tokens::color::strokeDefault;

    QString panelStyle = QString(
        "QFrame#streamInfoContainer, QFrame#syncStatusContainer, "
        "QFrame#recommendationsContainer {"
        "  background-color: %1;"
        "  border: 1px solid %2;"
        "  border-radius: %3px;"
        "}")
                            .arg(isDark ? tokens::darkColor::surfaceCard
                                        : tokens::color::surfaceCard)
                            .arg(border)
                            .arg(tokens::radius::md);

    this->setStyleSheet(panelStyle);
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
}

void AudioAnalysisWidget::updateHistoricalSamples(const QVector<AudioVideoSyncSample>& samples)
{
    m_historicalSamples = samples;
    // Future: use for trend visualization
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
}

void AudioAnalysisWidget::updateAudioStreamPanel()
{
    if (!m_streamInfoTable)
        return;

    m_streamInfoTable->setRowCount(0);

    // Helper lambda to add a row
    auto addRow = [this](const QString& property, const QString& value) {
        int row = m_streamInfoTable->rowCount();
        m_streamInfoTable->insertRow(row);

        auto* propItem = new QTableWidgetItem(property);
        propItem->setFlags(propItem->flags() & ~Qt::ItemIsEditable);
        m_streamInfoTable->setItem(row, 0, propItem);

        auto* valItem = new QTableWidgetItem(value);
        valItem->setFlags(valItem->flags() & ~Qt::ItemIsEditable);
        m_streamInfoTable->setItem(row, 1, valItem);
    };

    // Populate with stream info
    addRow("Codec", m_currentStreamInfo.codec.isEmpty() ? "N/A"
                                                         : m_currentStreamInfo.codec);
    addRow("Sample Rate",
           m_currentStreamInfo.sampleRate > 0
               ? QString::number(m_currentStreamInfo.sampleRate) + " Hz"
               : "N/A");
    addRow("Channels",
           m_currentStreamInfo.channels > 0 ? QString::number(m_currentStreamInfo.channels)
                                              : "N/A");
    addRow("Bitrate", m_currentStreamInfo.bitrate > 0 ? formatBitrate(m_currentStreamInfo.bitrate)
                                                        : "N/A");
    addRow("Packets Received", formatNumber(m_currentStreamInfo.packetsReceived));
    addRow("Packets Lost", formatNumber(m_currentStreamInfo.packetsLost));
    addRow("Jitter", QString::number(m_currentStreamInfo.averageJitterMs, 'f', 2) + " ms");
    addRow("Silence Frames", QString::number(m_currentStreamInfo.silenceFrames));
}

void AudioAnalysisWidget::updateSyncStatusPanel()
{
    if (m_delayValueLabel) {
        double delayAbs = qAbs(m_currentMetrics.videoToAudioDelayMs);
        m_delayValueLabel->setText(QString::number(delayAbs, 'f', 1) + " ms");
    }

    if (m_statusBadgeLabel) {
        m_statusBadgeLabel->setText(statusText(m_currentMetrics.status));
        QString bgColor = colorForStatus(m_currentMetrics.status);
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
            QString issueColor;
            switch (m_currentMetrics.status) {
                case SyncStatus::SEVERE_DESYNC:
                    issueColor = tokens::color::danger;
                    break;
                case SyncStatus::MILD_DESYNC:
                    issueColor = tokens::color::warning;
                    break;
                default:
                    issueColor = tokens::color::textPrimary;
            }
            m_primaryIssueLabel->setStyleSheet(
                QString("font-size: %1px; color: %2;")
                    .arg(tokens::font::body)
                    .arg(issueColor));
        }
    }

    if (m_secondaryIssuesTable) {
        m_secondaryIssuesTable->setRowCount(0);

        for (const QString& issue : m_currentMetrics.secondaryIssues) {
            int row = m_secondaryIssuesTable->rowCount();
            m_secondaryIssuesTable->insertRow(row);

            auto* item = new QTableWidgetItem(issue);
            item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            m_secondaryIssuesTable->setItem(row, 0, item);
        }
    }
}

QString AudioAnalysisWidget::colorForStatus(SyncStatus status) const
{
    switch (status) {
        case SyncStatus::SYNCHRONIZED:
            return tokens::color::success;  // green
        case SyncStatus::MILD_DESYNC:
            return tokens::color::warning;  // yellow
        case SyncStatus::SEVERE_DESYNC:
            return tokens::color::danger;  // red
        case SyncStatus::WAITING_FOR_DATA:
        case SyncStatus::AUDIO_ONLY:
        case SyncStatus::VIDEO_ONLY:
        default:
            return "#9ca3af";  // gray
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
