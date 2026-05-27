#include "AudioWaveformWidget.h"
#include "DesignTokens.h"

#include <QPainter>
#include <QPainterPath>
#include <QBrush>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QPushButton>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QLabel>
#include <cmath>
#include <algorithm>

namespace nccs {

AudioWaveformWidget::AudioWaveformWidget(QWidget* parent)
    : QWidget(parent),
      m_dspUpdateTimer(new QTimer(this)) {
    setMinimumHeight(300);
    setStyleSheet("background-color: transparent;");

    initializeUI();
    applyTheme();

    // Set up DSP update timer (2 Hz for spectrum calculations)
    connect(m_dspUpdateTimer, &QTimer::timeout, this, &AudioWaveformWidget::onDspUpdateTimeout);
    m_dspUpdateTimer->setInterval(DSP_UPDATE_MS);
}

AudioWaveformWidget::~AudioWaveformWidget() = default;

void AudioWaveformWidget::initializeUI() {
    auto mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->setSpacing(tokens::space::sm);

    // Mode buttons container
    m_modeButtons = new QWidget(this);
    auto btnLayout = new QHBoxLayout(m_modeButtons);
    btnLayout->setContentsMargins(tokens::space::md, tokens::space::sm,
                                  tokens::space::md, tokens::space::sm);
    btnLayout->setSpacing(tokens::space::sm);

    // Waveform mode button
    auto btnWaveform = new QPushButton(tr("Waveform"));
    btnWaveform->setCheckable(true);
    btnWaveform->setChecked(true);
    btnWaveform->setMaximumWidth(100);
    connect(btnWaveform, &QPushButton::clicked, this, [this]() {
        setDisplayMode(DisplayMode::Waveform);
    });

    // Spectrum mode button
    auto btnSpectrum = new QPushButton(tr("Spectrum"));
    btnSpectrum->setCheckable(true);
    btnSpectrum->setMaximumWidth(100);
    connect(btnSpectrum, &QPushButton::clicked, this, [this]() {
        setDisplayMode(DisplayMode::Spectrum);
    });

    // Combined mode button
    auto btnCombined = new QPushButton(tr("Combined"));
    btnCombined->setCheckable(true);
    btnCombined->setMaximumWidth(100);
    connect(btnCombined, &QPushButton::clicked, this, [this]() {
        setDisplayMode(DisplayMode::Combined);
    });

    btnLayout->addWidget(btnWaveform);
    btnLayout->addWidget(btnSpectrum);
    btnLayout->addWidget(btnCombined);
    btnLayout->addStretch();

    // Store button pointers for mode updates
    m_modeButtons->setProperty("waveformBtn", QVariant::fromValue(static_cast<QWidget*>(btnWaveform)));
    m_modeButtons->setProperty("spectrumBtn", QVariant::fromValue(static_cast<QWidget*>(btnSpectrum)));
    m_modeButtons->setProperty("combinedBtn", QVariant::fromValue(static_cast<QWidget*>(btnCombined)));

    mainLayout->addWidget(m_modeButtons);
    mainLayout->addStretch();
}

void AudioWaveformWidget::applyTheme() {
    bool isDarkMode = palette().color(QPalette::Base).lightness() < 128;

    if (isDarkMode) {
        m_colorBackground = QColor(tokens::darkColor::surfaceBase);
        m_colorWaveform = QColor("#22C55E");   // Emerald for visibility in dark mode
        m_colorGrid = QColor(tokens::darkColor::strokeDefault);
        m_colorText = QColor(tokens::darkColor::textSecondary);
        m_colorSpectrumLow = QColor(tokens::darkColor::info);
        m_colorSpectrumHigh = QColor(tokens::darkColor::danger);
    } else {
        m_colorBackground = QColor(tokens::color::surfaceBase);
        m_colorWaveform = QColor("#22C55E");   // Green
        m_colorGrid = QColor(tokens::color::strokeDefault);
        m_colorText = QColor(tokens::color::textSecondary);
        m_colorSpectrumLow = QColor(tokens::color::info);
        m_colorSpectrumHigh = QColor(tokens::color::danger);
    }

    m_waveformDirty = true;
    m_spectrumDirty = true;
    update();
}

void AudioWaveformWidget::setPcmData(const QByteArray& pcm, int sampleRate, int channels) {
    m_pcmData = pcm;
    m_sampleRate = sampleRate;
    m_channels = channels;

    m_channelCacheDirty = true;
    m_waveformDirty = true;
    m_spectrumDirty = true;

    // Start the DSP update timer
    if (!m_dspUpdateTimer->isActive() && sampleRate > 0) {
        m_dspUpdateTimer->start();
    }

    update();
}

void AudioWaveformWidget::updateDsp() {
    if (m_pcmData.isEmpty() || m_sampleRate == 0 || m_channels == 0) {
        return;
    }

    // Extract channels if needed
    if (m_channelCacheDirty) {
        m_leftChannelCache = extractChannel(0, 1);
        if (m_channels > 1) {
            m_rightChannelCache = extractChannel(1, 1);
        }
        m_channelCacheDirty = false;
    }

    // Compute spectrum
    if (!m_leftChannelCache.isEmpty()) {
        computeSpectrum(m_leftChannelCache, m_spectrumLeft);
        if (!m_rightChannelCache.isEmpty()) {
            computeSpectrum(m_rightChannelCache, m_spectrumRight);
        }
    }

    m_spectrumDirty = true;
    update();
}

void AudioWaveformWidget::setDisplayMode(DisplayMode mode) {
    if (m_displayMode == mode) {
        return;
    }

    m_displayMode = mode;

    // Update button states
    auto waveBtn = qobject_cast<QPushButton*>(
        m_modeButtons->property("waveformBtn").value<QWidget*>());
    auto specBtn = qobject_cast<QPushButton*>(
        m_modeButtons->property("spectrumBtn").value<QWidget*>());
    auto combBtn = qobject_cast<QPushButton*>(
        m_modeButtons->property("combinedBtn").value<QWidget*>());

    if (waveBtn) waveBtn->setChecked(mode == DisplayMode::Waveform || mode == DisplayMode::Combined);
    if (specBtn) specBtn->setChecked(mode == DisplayMode::Spectrum || mode == DisplayMode::Combined);
    if (combBtn) combBtn->setChecked(mode == DisplayMode::Combined);

    update();
}

void AudioWaveformWidget::clear() {
    m_pcmData.clear();
    m_sampleRate = 0;
    m_channels = 0;
    m_leftChannelCache.clear();
    m_rightChannelCache.clear();
    m_spectrumLeft.clear();
    m_spectrumRight.clear();
    m_waveformCache = QPixmap();
    m_spectrumCache = QPixmap();

    m_dspUpdateTimer->stop();
    update();
}

double AudioWaveformWidget::duration() const {
    if (m_sampleRate == 0 || m_channels == 0) {
        return 0.0;
    }

    int sampleCount = m_pcmData.size() / sizeof(qint16) / m_channels;
    return static_cast<double>(sampleCount) / m_sampleRate;
}

void AudioWaveformWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    m_waveformDirty = true;
    m_spectrumDirty = true;
}

void AudioWaveformWidget::paintEvent(QPaintEvent* event) {
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    // Calculate canvas area (below mode buttons)
    QRect canvasRect = rect();
    if (m_modeButtons) {
        canvasRect.setTop(m_modeButtons->height() + tokens::space::sm);
    }

    // Draw background
    painter.fillRect(canvasRect, m_colorBackground);

    if (m_pcmData.isEmpty()) {
        // Draw "no data" message with more emphasis
        painter.setPen(m_colorText);
        QFont font = this->font();
        font.setPointSize(font.pointSize() + 2);
        painter.setFont(font);
        painter.drawText(canvasRect, Qt::AlignCenter,
                        tr("⚠ No Audio Data\n\nRun RTSP analysis to capture audio stream data"));
        return;
    }

    // Render based on display mode
    if (m_displayMode == DisplayMode::Waveform) {
        if (m_waveformDirty) {
            renderWaveform();
        }
        if (!m_waveformCache.isNull()) {
            painter.drawPixmap(canvasRect.topLeft(), m_waveformCache);
        }
    } else if (m_displayMode == DisplayMode::Spectrum) {
        if (m_spectrumDirty) {
            renderSpectrum();
        }
        if (!m_spectrumCache.isNull()) {
            painter.drawPixmap(canvasRect.topLeft(), m_spectrumCache);
        }
    } else if (m_displayMode == DisplayMode::Combined) {
        // Split vertically
        int midY = canvasRect.top() + canvasRect.height() / 2;

        // Waveform in top half
        if (m_waveformDirty) {
            renderWaveform();
        }
        if (!m_waveformCache.isNull()) {
            QRect waveRect(canvasRect.left(), canvasRect.top(),
                          canvasRect.width(), midY - canvasRect.top());
            painter.drawPixmap(waveRect.topLeft(), m_waveformCache.scaled(
                waveRect.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        }

        // Spectrum in bottom half
        if (m_spectrumDirty) {
            renderSpectrum();
        }
        if (!m_spectrumCache.isNull()) {
            QRect specRect(canvasRect.left(), midY,
                          canvasRect.width(), canvasRect.bottom() - midY);
            painter.drawPixmap(specRect.topLeft(), m_spectrumCache.scaled(
                specRect.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
        }
    }
}

void AudioWaveformWidget::renderWaveform() {
    if (m_pcmData.isEmpty() || m_sampleRate == 0 || m_channels == 0) {
        m_waveformDirty = false;
        return;
    }

    QRect canvasRect = rect();
    if (m_modeButtons) {
        canvasRect.setTop(m_modeButtons->height() + tokens::space::sm);
    }

    if (canvasRect.width() <= 0 || canvasRect.height() <= 0) {
        return;
    }

    // Create pixmap
    m_waveformCache = QPixmap(canvasRect.size());
    m_waveformCache.fill(m_colorBackground);

    QPainter painter(&m_waveformCache);
    painter.setRenderHint(QPainter::Antialiasing, true);

    // Extract display time worth of samples
    int displaySamples = m_sampleRate * WAVEFORM_DISPLAY_TIME_S;
    int totalSamples = m_pcmData.size() / sizeof(qint16) / m_channels;
    int startSample = qMax(0, totalSamples - displaySamples);

    QVector<qint16> leftChannel;
    QVector<qint16> rightChannel;

    // Extract channels
    const qint16* data = reinterpret_cast<const qint16*>(m_pcmData.data());
    for (int i = startSample; i < totalSamples; ++i) {
        leftChannel.append(data[i * m_channels]);
        if (m_channels > 1) {
            rightChannel.append(data[i * m_channels + 1]);
        }
    }

    // Calculate downsampling
    int downsample = calculateDownsampleFactor(leftChannel.size(), canvasRect.width());

    // Draw grid lines
    painter.setPen(QPen(m_colorGrid, 1, Qt::DashLine));
    int gridSpacing = canvasRect.height() / 4;
    for (int y = gridSpacing; y < canvasRect.height(); y += gridSpacing) {
        painter.drawLine(0, y, canvasRect.width(), y);
    }

    // Draw center line
    painter.setPen(QPen(m_colorGrid, 1));
    painter.drawLine(0, canvasRect.height() / 2, canvasRect.width(), canvasRect.height() / 2);

    // Draw left channel (top half)
    QRect leftRect(0, 0, canvasRect.width(), canvasRect.height() / 2);
    drawWaveformChannel(painter, leftRect, leftChannel, false);

    // Draw right channel (bottom half) if stereo
    if (m_channels > 1) {
        QRect rightRect(0, canvasRect.height() / 2, canvasRect.width(), canvasRect.height() / 2);
        drawWaveformChannel(painter, rightRect, rightChannel, true);

        // Draw channel labels
        painter.setPen(m_colorText);
        painter.setFont(QFont("Arial", 10));
        painter.drawText(5, 15, "L");
        painter.drawText(5, canvasRect.height() / 2 + 15, "R");
    }

    // Draw time axis labels
    painter.setPen(m_colorText);
    painter.setFont(QFont("Arial", 9));
    double displayDuration = static_cast<double>(leftChannel.size()) / m_sampleRate;
    for (int i = 0; i <= 4; ++i) {
        int x = (i * canvasRect.width()) / 4;
        double time = startSample / static_cast<double>(m_sampleRate) + i * displayDuration / 4.0;
        QString timeStr = QString::asprintf("%.1fs", time);
        painter.drawText(x - 15, canvasRect.height() - 5, 30, 15, Qt::AlignHCenter, timeStr);
    }

    m_waveformDirty = false;
}

void AudioWaveformWidget::renderSpectrum() {
    if (m_spectrumLeft.isEmpty() || m_sampleRate == 0) {
        m_spectrumDirty = false;
        return;
    }

    QRect canvasRect = rect();
    if (m_modeButtons) {
        canvasRect.setTop(m_modeButtons->height() + tokens::space::sm);
    }

    if (canvasRect.width() <= 0 || canvasRect.height() <= 0) {
        return;
    }

    // Create pixmap
    m_spectrumCache = QPixmap(canvasRect.size());
    m_spectrumCache.fill(m_colorBackground);

    QPainter painter(&m_spectrumCache);
    painter.setRenderHint(QPainter::Antialiasing, true);

    // Frequency range: 0-20kHz
    double maxFreq = 20000.0;
    int bins = m_spectrumLeft.size();
    double freqPerBin = maxFreq / bins;

    // Draw grid
    painter.setPen(QPen(m_colorGrid, 1, Qt::DashLine));
    QVector<int> gridFreqs = {0, 1000, 5000, 10000, 15000, 20000};
    for (int freq : gridFreqs) {
        int x = (freq / maxFreq) * canvasRect.width();
        painter.drawLine(x, 0, x, canvasRect.height());
    }

    // Draw horizontal grid lines
    int gridSpacing = canvasRect.height() / 4;
    for (int y = gridSpacing; y < canvasRect.height(); y += gridSpacing) {
        painter.drawLine(0, y, canvasRect.width(), y);
    }

    // Draw left channel spectrum
    if (!m_spectrumLeft.isEmpty()) {
        QPainterPath path;
        bool firstPoint = true;

        for (int i = 0; i < m_spectrumLeft.size(); ++i) {
            float magnitude = m_spectrumLeft[i];
            double freqX = (i * freqPerBin) / maxFreq;
            int x = static_cast<int>(freqX * canvasRect.width());

            // Normalize magnitude to canvas height (-100dB to 0dB range)
            float normalized = (magnitude + 100.0f) / 100.0f;
            normalized = qBound(0.0f, normalized, 1.0f);
            int y = canvasRect.height() - static_cast<int>(normalized * canvasRect.height());

            if (firstPoint) {
                path.moveTo(x, y);
                firstPoint = false;
            } else {
                path.lineTo(x, y);
            }
        }

        painter.setPen(QPen(m_colorWaveform, 2));
        painter.drawPath(path);

        // Fill area under curve
        path.lineTo(canvasRect.width(), canvasRect.height());
        path.lineTo(0, canvasRect.height());
        path.closeSubpath();
        QColor fillColor = m_colorWaveform;
        fillColor.setAlpha(50);
        painter.fillPath(path, fillColor);
    }

    // Draw right channel spectrum (stereo)
    if (m_channels > 1 && !m_spectrumRight.isEmpty()) {
        QPainterPath path;
        bool firstPoint = true;

        for (int i = 0; i < m_spectrumRight.size(); ++i) {
            float magnitude = m_spectrumRight[i];
            double freqX = (i * freqPerBin) / maxFreq;
            int x = static_cast<int>(freqX * canvasRect.width());

            float normalized = (magnitude + 100.0f) / 100.0f;
            normalized = qBound(0.0f, normalized, 1.0f);
            int y = canvasRect.height() - static_cast<int>(normalized * canvasRect.height());

            if (firstPoint) {
                path.moveTo(x, y);
                firstPoint = false;
            } else {
                path.lineTo(x, y);
            }
        }

        QColor rightColor = m_colorSpectrumHigh;
        painter.setPen(QPen(rightColor, 2, Qt::DashLine));
        painter.drawPath(path);
    }

    // Draw frequency axis labels
    painter.setPen(m_colorText);
    painter.setFont(QFont("Arial", 9));
    for (int freq : gridFreqs) {
        int x = (freq / maxFreq) * canvasRect.width();
        QString freqStr = freq >= 1000 ? QString::asprintf("%dkHz", freq / 1000)
                                        : QString::asprintf("%dHz", freq);
        painter.drawText(x - 20, canvasRect.height() - 15, 40, 15, Qt::AlignHCenter, freqStr);
    }

    // Draw magnitude axis label
    painter.drawText(5, 5, "dB");

    m_spectrumDirty = false;
}

void AudioWaveformWidget::drawWaveformChannel(QPainter& painter, const QRect& rect,
                                              const QVector<qint16>& channelData, bool isRight) {
    if (channelData.isEmpty() || rect.width() <= 0 || rect.height() <= 0) {
        return;
    }

    int downsample = calculateDownsampleFactor(channelData.size(), rect.width());
    int centerY = rect.top() + rect.height() / 2;
    int totalSamples = channelData.size();

    QPainterPath path;
    bool firstPoint = true;

    for (int i = 0; i < totalSamples; i += downsample) {
        double normalized = channelData[i] / 32768.0;  // Normalize to [-1, 1]
        int x = rect.left() + static_cast<long long>(i) * rect.width() / totalSamples;
        int y = centerY - normalized * rect.height() / 2;

        if (firstPoint) {
            path.moveTo(x, y);
            firstPoint = false;
        } else {
            path.lineTo(x, y);
        }
    }

    // Extend to right edge to ensure full-width coverage
    int lastX = rect.left() + static_cast<long long>(totalSamples - 1) * rect.width() / totalSamples;
    if (lastX < rect.right()) {
        double normalized = channelData[totalSamples - 1] / 32768.0;
        int y = centerY - normalized * rect.height() / 2;
        path.lineTo(rect.right(), y);
    }

    painter.setPen(QPen(m_colorWaveform, 1));
    painter.drawPath(path);

    // Fill area under curve with semi-transparent color
    QColor fillColor = m_colorWaveform;
    fillColor.setAlpha(30);
    painter.fillPath(path, fillColor);
}

QVector<qint16> AudioWaveformWidget::extractChannel(int channelIndex, int downsampleFactor) {
    if (m_pcmData.isEmpty() || m_sampleRate == 0 || m_channels == 0) {
        return QVector<qint16>();
    }

    QVector<qint16> result;
    const qint16* data = reinterpret_cast<const qint16*>(m_pcmData.data());
    int totalSamples = m_pcmData.size() / sizeof(qint16) / m_channels;

    for (int i = 0; i < totalSamples; i += downsampleFactor) {
        result.append(data[i * m_channels + channelIndex]);
    }

    return result;
}

// Cooley-Tukey radix-2 in-place FFT (decimation-in-time)
static void fftInPlace(QVector<float>& re, QVector<float>& im) {
    const int n = re.size();

    // Bit-reversal permutation
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) {
            j ^= bit;
        }
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }

    // Cooley-Tukey butterfly stages
    for (int len = 2; len <= n; len <<= 1) {
        const float angle = -2.0f * static_cast<float>(M_PI) / static_cast<float>(len);
        const float wlenRe = std::cos(angle);
        const float wlenIm = std::sin(angle);

        for (int i = 0; i < n; i += len) {
            float wRe = 1.0f;
            float wIm = 0.0f;
            for (int j = 0; j < len / 2; ++j) {
                const float uRe = re[i + j];
                const float uIm = im[i + j];
                const float vRe = re[i + j + len / 2] * wRe - im[i + j + len / 2] * wIm;
                const float vIm = re[i + j + len / 2] * wIm + im[i + j + len / 2] * wRe;
                re[i + j] = uRe + vRe;
                im[i + j] = uIm + vIm;
                re[i + j + len / 2] = uRe - vRe;
                im[i + j + len / 2] = uIm - vIm;
                const float newWRe = wRe * wlenRe - wIm * wlenIm;
                const float newWIm = wRe * wlenIm + wIm * wlenRe;
                wRe = newWRe;
                wIm = newWIm;
            }
        }
    }
}

static int nextPowerOf2(int n) {
    int p = 1;
    while (p < n) p <<= 1;
    return p;
}

void AudioWaveformWidget::computeSpectrum(const QVector<qint16>& channelData,
                                          QVector<float>& output) {
    if (channelData.isEmpty()) {
        output.clear();
        return;
    }

    const int bins = m_spectrumBins;
    const int rawSize = qMin(4096, static_cast<int>(channelData.size()));
    const int fftSize = nextPowerOf2(rawSize);

    // Use thread-local buffers to avoid per-frame allocation
    thread_local QVector<float> reBuf;
    thread_local QVector<float> imBuf;
    reBuf.resize(fftSize);
    imBuf.resize(fftSize);

    // Copy with Hann window and normalization
    const float norm = 1.0f / 32768.0f;
    const float windowScale = 2.0f / static_cast<float>(rawSize - 1);
    for (int i = 0; i < rawSize; ++i) {
        const float w = 0.5f * (1.0f - std::cos(static_cast<float>(M_PI) * i * windowScale));
        reBuf[i] = static_cast<float>(channelData[i]) * norm * w;
        imBuf[i] = 0.0f;
    }
    for (int i = rawSize; i < fftSize; ++i) {
        reBuf[i] = 0.0f;
        imBuf[i] = 0.0f;
    }

    // In-place FFT: O(N log N) instead of O(N*K)
    fftInPlace(reBuf, imBuf);

    // Extract magnitude spectrum for requested bins
    output.resize(bins);
    const int halfFft = fftSize / 2;
    for (int k = 0; k < bins; ++k) {
        const int idx = (k * halfFft) / bins;
        const float mag = std::sqrt(reBuf[idx] * reBuf[idx] + imBuf[idx] * imBuf[idx]);
        output[k] = toDb(mag);
    }
}

float AudioWaveformWidget::toDb(float magnitude) {
    if (magnitude < 1e-10f) {
        return -100.0f;
    }
    return 20.0f * std::log10(magnitude);
}

int AudioWaveformWidget::calculateDownsampleFactor(int dataSize, int maxPixels) {
    if (dataSize <= 0 || maxPixels <= 0) {
        return 1;
    }
    return qMax(1, dataSize / maxPixels);
}

QColor AudioWaveformWidget::getThemeColor(const QString& key) const {
    // Placeholder for theme color lookup
    // In production, integrate with project's theme system
    return m_colorText;
}

void AudioWaveformWidget::onDspUpdateTimeout() {
    updateDsp();
}

} // namespace nccs
