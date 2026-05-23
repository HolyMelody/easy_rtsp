// Simple compilation test for AudioVideoSyncAnalyzer
#include "RTSPProbe/src/analysis/AudioVideoSyncAnalyzer.h"
#include "RTSPProbe/src/analysis/AudioVideoSyncModels.h"
#include <QDebug>

int main() {
    // Create analyzer instance
    nccs::AudioVideoSyncAnalyzer analyzer;
    
    // Simulate video GOP arrival
    for (int i = 0; i < 10; ++i) {
        analyzer.addVideoGopTimestamp(90000 * i, i, 90000);
    }
    
    // Simulate audio frame arrival
    for (int i = 0; i < 20; ++i) {
        analyzer.addAudioFrameTimestamp(48000 * i, i, 48000);
    }
    
    // Get current metrics
    nccs::AudioVideoSyncMetrics metrics = analyzer.getCurrentMetrics();
    
    // Verify metrics structure
    if (metrics.status == nccs::SyncStatus::SYNCHRONIZED ||
        metrics.status == nccs::SyncStatus::WAITING_FOR_DATA) {
        qDebug() << "AudioVideoSyncAnalyzer test passed!";
        qDebug() << "Status:" << (int)metrics.status;
        qDebug() << "Delay:" << metrics.videoToAudioDelayMs;
    }
    
    // Get historical samples
    auto samples = analyzer.getHistoricalSamples(5);
    qDebug() << "Got" << samples.size() << "samples";
    
    // Reset analyzer
    analyzer.reset();
    qDebug() << "Analyzer reset successfully";
    
    return 0;
}
