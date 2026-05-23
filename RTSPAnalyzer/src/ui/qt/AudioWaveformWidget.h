#pragma once

#include <QWidget>
#include <QByteArray>
#include <QVector>
#include <QTimer>
#include <QPixmap>
#include <memory>

namespace nccs {

/**
 * @class AudioWaveformWidget
 * @brief Real-time audio waveform and spectrum display widget
 *
 * Displays audio stream visualization in two modes:
 * - Waveform: Time-domain representation of PCM samples (L/R channels separated)
 * - Spectrum: Frequency-domain representation via FFT (0-20kHz range)
 *
 * Features:
 * - Stereo channel separation (left/right)
 * - Efficient downsampling for large data sets
 * - Theme-aware rendering (light/dark mode)
 * - Smooth animation and caching
 * - Responsive UI with mode switching
 *
 * Usage:
 * @code
 * AudioWaveformWidget* widget = new AudioWaveformWidget(this);
 * widget->setPcmData(audioData, 48000, 2);
 * widget->setDisplayMode(AudioWaveformWidget::DisplayMode::Waveform);
 * @endcode
 */
class AudioWaveformWidget : public QWidget {
    Q_OBJECT

public:
    /**
     * @enum DisplayMode
     * @brief Display mode selector
     */
    enum class DisplayMode {
        Waveform,   ///< Time-domain waveform display
        Spectrum,   ///< Frequency-domain spectrum display (FFT)
        Combined    ///< Both waveform and spectrum stacked
    };
    Q_ENUM(DisplayMode)

    /**
     * @brief Constructor
     * @param parent Parent widget
     */
    explicit AudioWaveformWidget(QWidget* parent = nullptr);

    /**
     * @brief Destructor
     */
    ~AudioWaveformWidget();

    /**
     * @brief Set PCM audio data
     * @param pcm Raw PCM samples (16-bit signed, interleaved for stereo)
     * @param sampleRate Sample rate in Hz (e.g., 48000)
     * @param channels Number of audio channels (1=mono, 2=stereo)
     *
     * Data format: For stereo, interleaved L/R: [L0, R0, L1, R1, ...]
     */
    void setPcmData(const QByteArray& pcm, int sampleRate, int channels);

    /**
     * @brief Update spectrum display (trigger FFT calculation)
     *
     * Recalculates FFT if data has changed. Called automatically
     * by an internal timer, but can be invoked manually.
     */
    void updateDsp();

    /**
     * @brief Switch display mode
     * @param mode New display mode (Waveform, Spectrum, or Combined)
     */
    void setDisplayMode(DisplayMode mode);

    /**
     * @brief Get current display mode
     * @return Current display mode
     */
    DisplayMode displayMode() const { return m_displayMode; }

    /**
     * @brief Clear all data and reset display
     */
    void clear();

    /**
     * @brief Get the current sample rate
     * @return Sample rate in Hz, or 0 if no data is set
     */
    int sampleRate() const { return m_sampleRate; }

    /**
     * @brief Get the number of channels
     * @return Channel count (1=mono, 2=stereo), or 0 if no data is set
     */
    int channels() const { return m_channels; }

    /**
     * @brief Get the duration of current audio data in seconds
     * @return Duration in seconds
     */
    double duration() const;

protected:
    /**
     * @brief Handle widget resize
     * @param event Resize event
     */
    void resizeEvent(QResizeEvent* event) override;

    /**
     * @brief Handle widget paint
     * @param event Paint event
     */
    void paintEvent(QPaintEvent* event) override;

private slots:
    /**
     * @brief Periodic DSP update triggered by timer
     */
    void onDspUpdateTimeout();

private:
    /**
     * @brief Initialize UI components (mode switch buttons)
     */
    void initializeUI();

    /**
     * @brief Apply theme-aware colors and styling
     */
    void applyTheme();

    /**
     * @brief Render waveform to cached pixmap
     */
    void renderWaveform();

    /**
     * @brief Render spectrum to cached pixmap
     */
    void renderSpectrum();

    /**
     * @brief Draw waveform for a single channel
     * @param painter QPainter to draw on
     * @param rect Rectangle to draw in
     * @param channelData Audio samples for this channel
     * @param isRight True if drawing right channel below the line
     */
    void drawWaveformChannel(QPainter& painter, const QRect& rect,
                            const QVector<qint16>& channelData, bool isRight);

    /**
     * @brief Extract channel data from interleaved PCM
     * @param channelIndex 0 for left, 1 for right
     * @param downsampleFactor Downsampling factor (1 = no downsampling)
     * @return Vector of channel samples
     */
    QVector<qint16> extractChannel(int channelIndex, int downsampleFactor);

    /**
     * @brief Compute spectrum data via simple DFT
     * @param channelData Input channel samples
     * @param output Output magnitude spectrum (dB)
     *
     * Note: Full FFT implementation can be added later
     */
    void computeSpectrum(const QVector<qint16>& channelData,
                        QVector<float>& output);

    /**
     * @brief Convert linear magnitude to dB scale
     * @param magnitude Linear magnitude value
     * @return Magnitude in decibels
     */
    static float toDb(float magnitude);

    /**
     * @brief Calculate optimal downsampling factor
     * @param dataSize Number of samples
     * @param maxPixels Maximum pixels to draw
     * @return Downsampling factor (>= 1)
     */
    static int calculateDownsampleFactor(int dataSize, int maxPixels);

    /**
     * @brief Get color from theme
     * @param key Color token key name
     * @return QColor for the current theme
     */
    QColor getThemeColor(const QString& key) const;

    // ===== UI Components =====
    QWidget* m_modeButtons = nullptr;  ///< Mode switching button container

    // ===== Display State =====
    DisplayMode m_displayMode = DisplayMode::Waveform;
    QPixmap m_waveformCache;           ///< Cached waveform rendering
    QPixmap m_spectrumCache;           ///< Cached spectrum rendering
    bool m_waveformDirty = true;       ///< Waveform needs redraw
    bool m_spectrumDirty = true;       ///< Spectrum needs redraw

    // ===== Audio Data =====
    QByteArray m_pcmData;              ///< Raw PCM samples
    int m_sampleRate = 0;              ///< Sample rate in Hz
    int m_channels = 0;                ///< Number of channels

    // Extracted and cached channel data
    QVector<qint16> m_leftChannelCache;
    QVector<qint16> m_rightChannelCache;
    bool m_channelCacheDirty = true;

    // Spectrum cache
    QVector<float> m_spectrumLeft;     ///< Magnitude spectrum (dB) for left
    QVector<float> m_spectrumRight;    ///< Magnitude spectrum (dB) for right
    int m_spectrumBins = 512;          ///< Number of FFT bins

    // ===== Performance & Timing =====
    QTimer* m_dspUpdateTimer = nullptr; ///< Timer for periodic DSP updates
    static constexpr int DSP_UPDATE_MS = 500;  ///< FFT update interval (ms)
    static constexpr int WAVEFORM_DISPLAY_TIME_S = 1;  ///< Show 1 second of waveform
    static constexpr int MAX_WAVEFORM_PIXELS = 800;     ///< Max pixels for waveform

    // ===== Theme Colors =====
    QColor m_colorWaveform;            ///< Waveform line color (green)
    QColor m_colorBackground;          ///< Canvas background
    QColor m_colorGrid;                ///< Grid lines
    QColor m_colorText;                ///< Text labels
    QColor m_colorSpectrumLow;         ///< Spectrum low freq (blue)
    QColor m_colorSpectrumHigh;        ///< Spectrum high freq (red)
};

} // namespace nccs
