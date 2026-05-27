#pragma once

/**
 * @file AUDIO_WAVEFORM_INTEGRATION_GUIDE.md
 * @brief Integration guide for AudioWaveformWidget into the audio analysis system
 */

# AudioWaveformWidget Integration Guide

## Overview

AudioWaveformWidget is a new Qt component for real-time visualization of audio streams
in both time-domain (waveform) and frequency-domain (spectrum) representations.

## File Locations

- **Header**: `RTSPAnalyzer/src/ui/qt/AudioWaveformWidget.h`
- **Implementation**: `RTSPAnalyzer/src/ui/qt/AudioWaveformWidget.cpp`
- **CMake Config**: Updated in `RTSPAnalyzer/CMakeLists.txt` (line 67)

## Integration Steps

### 1. Add to AudioAnalysisWidget

File: `RTSPAnalyzer/src/ui/qt/AudioAnalysisWidget.h`

```cpp
#include "AudioWaveformWidget.h"

class AudioAnalysisWidget : public QWidget {
    // ...
private:
    AudioWaveformWidget* m_waveformWidget = nullptr;  // Add this member
};
```

### 2. Initialize in Constructor

File: `RTSPAnalyzer/src/ui/qt/AudioAnalysisWidget.cpp`

```cpp
AudioAnalysisWidget::AudioAnalysisWidget(QWidget* parent)
    : QWidget(parent) {

    // ... existing initialization ...

    // Create waveform widget (in initializeUI())
    m_waveformWidget = new AudioWaveformWidget(this);
    
    // Add to layout (typically in a tab or splitter)
    m_mainLayout->addWidget(m_waveformWidget);  // or tabWidget->addTab(m_waveformWidget, "Waveform");
}
```

### 3. Connect Audio Data Signals

File: `RTSPAnalyzer/src/ui/qt/AudioAnalysisWidget.cpp`

```cpp
// In setupConnections() method:

// Connect audio decoder output to waveform display
connect(audioDecoder, QOverload<const QByteArray&, int, int>::of(&AudioStreamDecoder::pcmDataReady),
        m_waveformWidget, &AudioWaveformWidget::setPcmData);
```

Alternative (if using RTSPAnalyzerThread):

```cpp
// In RTSPAnalyzerThread or appropriate analysis provider
connect(audioAnalyzer, &AudioVideoSyncAnalyzer::audioDataUpdated,
        this, [this](const QByteArray& pcm, int sampleRate, int channels) {
            if (m_waveformWidget) {
                m_waveformWidget->setPcmData(pcm, sampleRate, channels);
            }
        });
```

### 4. Handle Stream Info Updates

```cpp
void AudioAnalysisWidget::setAudioStreamInfo(const AudioStreamInfo& info) {
    m_currentStreamInfo = info;
    // Pass sample rate and channels to waveform if not via decoder signal
    // m_waveformWidget will use this info when setPcmData is called
}
```

### 5. Theme Integration

The component automatically respects the application theme (light/dark mode) through
Qt's palette system. No additional integration needed.

For manual theme refresh:
```cpp
void AudioAnalysisWidget::updateTheme() {
    // ... existing theme updates ...
    // AudioWaveformWidget will detect palette changes automatically
}
```

### 6. Clear Data on Session End

```cpp
void AudioAnalysisWidget::clear() {
    // ... existing clear logic ...
    if (m_waveformWidget) {
        m_waveformWidget->clear();
    }
}
```

## Data Flow Diagram

```
AudioStreamDecoder
    |
    +--[pcmDataReady(data, sampleRate, channels)]-->
                                                   AudioWaveformWidget
                                                       |
                                                       +-- renderWaveform()
                                                       |
                                                       +-- updateDsp() [periodic]
                                                       |
                                                       +-- paintEvent()
                                                       |
                                                       v
                                                   User Display
```

## PCM Data Format

The component expects:
- **Format**: 16-bit signed PCM (qint16)
- **Layout**: Interleaved channels (for stereo: L, R, L, R, ...)
- **Sample Rate**: 8kHz to 96kHz (typical: 48kHz)
- **Channels**: 1 (mono) or 2 (stereo)

Example raw audio preparation:
```cpp
// Assuming you have decoded audio samples:
QByteArray pcmBuffer;

for (int i = 0; i < numSamples; ++i) {
    qint16 leftSample = getLeftSample(i);
    qint16 rightSample = getRightSample(i);

    // Append interleaved
    pcmBuffer.append(reinterpret_cast<const char*>(&leftSample), sizeof(qint16));
    pcmBuffer.append(reinterpret_cast<const char*>(&rightSample), sizeof(qint16));
}

// Update waveform
m_waveformWidget->setPcmData(pcmBuffer, 48000, 2);
```

## Display Modes

Users can switch between three modes via the UI buttons:

1. **Waveform** (default)
   - Shows time-domain representation
   - Last 1 second of audio
   - Stereo channels vertically stacked
   - Green waveform, transparent fill

2. **Spectrum**
   - Shows frequency-domain (0-20kHz)
   - FFT magnitude in decibels
   - Color gradient (blue → red, low → high frequency)
   - Updated every 500ms

3. **Combined**
   - Waveform (top 50%)
   - Spectrum (bottom 50%)
   - Both update independently

## Performance Optimizations

### Memory Management
- PCM buffer stored in memory (consider limiting history for long streams)
- Recommend: ~60 second history maximum (~12 MB for 48kHz stereo)
- Implement circular buffer if needed for continuous monitoring

### Rendering
- Waveform rendered to pixmap cache only on data change or resize
- Spectrum computed at 2 Hz (500ms interval) via QTimer
- Downsampling applied automatically for large datasets

### Future: Real FFT
Currently uses simple DFT. Replace `computeSpectrum()` with FFTW3 for better performance:

```cpp
// Future implementation
#include <fftw3.h>

void AudioWaveformWidget::computeSpectrumFFTW(const QVector<qint16>& channelData,
                                              QVector<float>& output) {
    // Use FFTW3 for O(n log n) performance instead of O(n²)
    // See FFTW documentation for integration
}
```

## Troubleshooting

### No display appears
- Verify PCM data is set: `waveform->setPcmData(data, rate, channels);`
- Check sampleRate > 0 and channels > 0
- Verify QByteArray size = (numSamples * channels * sizeof(qint16))

### Waveform looks distorted
- Confirm PCM data is 16-bit signed integer format
- Check interleaving: samples should be [L0, R0, L1, R1, ...] for stereo
- Verify normalization in `drawWaveformChannel()`: dividing by 32768.0

### Spectrum not updating
- Check timer interval (DSP_UPDATE_MS = 500ms)
- Verify audio data is being supplied continuously
- Simple DFT may be slow on large buffers (> 4096 samples)

### Theme not applied
- Component detects palette at construction time
- Theme colors are set via `applyTheme()` in constructor
- For runtime theme changes, integrate with ThemeManager signal

## Testing

Minimal test code:

```cpp
#include "AudioWaveformWidget.h"
#include <cmath>

void testAudioWaveform() {
    QWidget window;
    AudioWaveformWidget waveform(&window);

    // Generate 1 kHz sine wave test data
    QByteArray testPCM;
    int sampleRate = 48000;
    int duration = 2;  // 2 seconds

    for (int i = 0; i < sampleRate * duration; ++i) {
        double t = static_cast<double>(i) / sampleRate;
        qint16 sample = static_cast<qint16>(16384 * std::sin(2 * M_PI * 1000 * t));
        
        testPCM.append(reinterpret_cast<char*>(&sample), sizeof(qint16));  // L
        testPCM.append(reinterpret_cast<char*>(&sample), sizeof(qint16));  // R
    }

    waveform.setPcmData(testPCM, sampleRate, 2);
    waveform.setDisplayMode(AudioWaveformWidget::DisplayMode::Combined);
    waveform.show();

    // Observe: Green sine wave in waveform, peak at 1kHz in spectrum
}
```

## Related Components

- **AudioAnalysisWidget**: Parent container for sync metrics (keeps separate from waveform)
- **AudioStreamDecoder**: Provides PCM data
- **DesignTokens**: Theme colors and spacing tokens
- **UiTheme**: Global theme manager

## Notes

- Phase 1 focuses on waveform display; spectrum uses simple DFT
- No FFT library required yet (can add FFTW3 later if needed)
- Component is self-contained and can be used independently
- Thread-safe if data updates come from different thread (QTimer runs in UI thread)

## Future Roadmap

1. **Audio Statistics**: RMS, peak, LUFS meters
2. **Scrollable History**: Pan/zoom controls
3. **Stereo Correlation**: Cross-channel visualization
4. **3D Waterfall**: Time-frequency-magnitude 3D plot
5. **Real FFT**: FFTW3 integration for better performance
6. **Export**: PNG/SVG waveform and spectrum export

