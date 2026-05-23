// Quick compile test for AudioVideoSyncAnalyzer
#include "RTSPProbe/src/analysis/AudioVideoSyncAnalyzer.h"
#include <iostream>

int main() {
    nccs::AudioVideoSyncAnalyzer analyzer;
    
    // Test adding video GOP timestamp
    analyzer.addVideoGopTimestamp(1000000, 0, 90000);
    
    // Test adding audio frame timestamp
    analyzer.addAudioFrameTimestamp(2000000, 0, 48000);
    
    // Test getting metrics
    auto metrics = analyzer.getCurrentMetrics();
    
    // Test getting samples
    auto samples = analyzer.getHistoricalSamples(10);
    
    // Test reset
    analyzer.reset();
    
    std::cout << "AudioVideoSyncAnalyzer compiles successfully!" << std::endl;
    return 0;
}
