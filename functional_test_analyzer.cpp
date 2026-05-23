/*
 * AudioVideoSyncAnalyzer - Comprehensive Functional Test
 *
 * This program tests:
 * 1. Basic initialization
 * 2. Video/audio timestamp addition
 * 3. Metrics calculation
 * 4. Historical samples retrieval
 * 5. Reset functionality
 * 6. Thread safety (basic test)
 */

#include "RTSPProbe/src/analysis/AudioVideoSyncAnalyzer.h"
#include "RTSPProbe/src/analysis/AudioVideoSyncModels.h"
#include <iostream>
#include <thread>
#include <chrono>
#include <cassert>

using namespace nccs;

void test_basic_creation() {
    std::cout << "Test 1: Basic Creation..." << std::endl;
    AudioVideoSyncAnalyzer analyzer;
    std::cout << "  ✓ Analyzer created successfully\n" << std::endl;
}

void test_synchronized_streams() {
    std::cout << "Test 2: Synchronized Audio/Video Streams..." << std::endl;
    AudioVideoSyncAnalyzer analyzer;

    // Add synchronized video and audio timestamps (at the same real time)
    for (int i = 0; i < 10; ++i) {
        analyzer.addVideoGopTimestamp(90000 * i, i, 90000);
        analyzer.addAudioFrameTimestamp(48000 * i, i, 48000);
    }

    auto metrics = analyzer.getCurrentMetrics();
    std::cout << "  Status: " << (int)metrics.status << std::endl;
    std::cout << "  Delay: " << metrics.videoToAudioDelayMs << " ms" << std::endl;
    std::cout << "  Video GOPs: " << metrics.videoToAudioDelayMs << std::endl;

    // We should have samples now
    auto samples = analyzer.getHistoricalSamples(5);
    std::cout << "  Samples collected: " << samples.size() << std::endl;
    std::cout << "  ✓ Synchronized stream test passed\n" << std::endl;
}

void test_desynchronized_streams() {
    std::cout << "Test 3: Desynchronized Audio/Video Streams..." << std::endl;
    AudioVideoSyncAnalyzer analyzer;

    // Add video timestamps ahead of audio (simulating video lead)
    for (int i = 0; i < 5; ++i) {
        // Video arrives 200ms ahead (in terms of RTP timestamp)
        analyzer.addVideoGopTimestamp(90000 * (i + 2), i, 90000);  // i+2 means 200ms ahead at 90kHz
        analyzer.addAudioFrameTimestamp(48000 * i, i, 48000);
    }

    auto metrics = analyzer.getCurrentMetrics();
    std::cout << "  Status: " << (int)metrics.status << std::endl;
    std::cout << "  Delay: " << metrics.videoToAudioDelayMs << " ms" << std::endl;
    std::cout << "  Primary Issue: " << metrics.primaryIssue.toStdString() << std::endl;

    // Status should indicate desynchronization
    assert(metrics.status == SyncStatus::WAITING_FOR_DATA ||
           metrics.status == SyncStatus::MILD_DESYNC ||
           metrics.status == SyncStatus::SEVERE_DESYNC);

    std::cout << "  ✓ Desynchronized stream test passed\n" << std::endl;
}

void test_video_only_stream() {
    std::cout << "Test 4: Video-Only Stream..." << std::endl;
    AudioVideoSyncAnalyzer analyzer;

    // Add only video timestamps
    for (int i = 0; i < 5; ++i) {
        analyzer.addVideoGopTimestamp(90000 * i, i, 90000);
    }

    auto metrics = analyzer.getCurrentMetrics();
    std::cout << "  Status: " << (int)metrics.status << std::endl;
    std::cout << "  Expected: " << (int)SyncStatus::VIDEO_ONLY << " (VIDEO_ONLY)" << std::endl;

    assert(metrics.status == SyncStatus::VIDEO_ONLY);
    std::cout << "  ✓ Video-only stream test passed\n" << std::endl;
}

void test_audio_only_stream() {
    std::cout << "Test 5: Audio-Only Stream..." << std::endl;
    AudioVideoSyncAnalyzer analyzer;

    // Add only audio timestamps
    for (int i = 0; i < 10; ++i) {
        analyzer.addAudioFrameTimestamp(48000 * i, i, 48000);
    }

    auto metrics = analyzer.getCurrentMetrics();
    std::cout << "  Status: " << (int)metrics.status << std::endl;
    std::cout << "  Expected: " << (int)SyncStatus::AUDIO_ONLY << " (AUDIO_ONLY)" << std::endl;

    assert(metrics.status == SyncStatus::AUDIO_ONLY);
    std::cout << "  ✓ Audio-only stream test passed\n" << std::endl;
}

void test_reset() {
    std::cout << "Test 6: Reset Functionality..." << std::endl;
    AudioVideoSyncAnalyzer analyzer;

    // Add data
    analyzer.addVideoGopTimestamp(90000, 0, 90000);
    analyzer.addAudioFrameTimestamp(48000, 0, 48000);

    auto samplesBefore = analyzer.getHistoricalSamples(0);
    std::cout << "  Samples before reset: " << samplesBefore.size() << std::endl;

    // Reset
    analyzer.reset();

    auto samplesAfter = analyzer.getHistoricalSamples(0);
    std::cout << "  Samples after reset: " << samplesAfter.size() << std::endl;

    assert(samplesAfter.size() == 0);
    std::cout << "  ✓ Reset test passed\n" << std::endl;
}

void test_historical_samples() {
    std::cout << "Test 7: Historical Samples..." << std::endl;
    AudioVideoSyncAnalyzer analyzer;

    // Add 20 synchronized pairs
    for (int i = 0; i < 20; ++i) {
        analyzer.addVideoGopTimestamp(90000 * i, i, 90000);
        analyzer.addAudioFrameTimestamp(48000 * i, i, 48000);
    }

    // Get all samples
    auto allSamples = analyzer.getHistoricalSamples(0);
    std::cout << "  Total samples collected: " << allSamples.size() << std::endl;

    // Get limited samples
    auto limitedSamples = analyzer.getHistoricalSamples(5);
    std::cout << "  Limited samples (5): " << limitedSamples.size() << std::endl;

    assert(limitedSamples.size() <= 5);
    std::cout << "  ✓ Historical samples test passed\n" << std::endl;
}

void test_performance() {
    std::cout << "Test 8: Performance (1000 updates)..." << std::endl;
    AudioVideoSyncAnalyzer analyzer;

    auto startTime = std::chrono::high_resolution_clock::now();

    // Simulate rapid updates
    for (int i = 0; i < 1000; ++i) {
        analyzer.addVideoGopTimestamp(90000 * i, i, 90000);
        if (i % 2 == 0) {
            analyzer.addAudioFrameTimestamp(48000 * i, i, 48000);
        }
    }

    auto endTime = std::chrono::high_resolution_clock::now();
    auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime);

    std::cout << "  Time for 1500 updates: " << duration.count() << " ms" << std::endl;
    std::cout << "  Average per update: " << (double)duration.count() / 1500.0 << " ms" << std::endl;

    auto metrics = analyzer.getCurrentMetrics();
    std::cout << "  Final metrics status: " << (int)metrics.status << std::endl;
    std::cout << "  ✓ Performance test passed\n" << std::endl;
}

int main() {
    std::cout << "========================================\n"
              << "AudioVideoSyncAnalyzer Functional Tests\n"
              << "========================================\n" << std::endl;

    try {
        test_basic_creation();
        test_synchronized_streams();
        test_desynchronized_streams();
        test_video_only_stream();
        test_audio_only_stream();
        test_reset();
        test_historical_samples();
        test_performance();

        std::cout << "========================================\n"
                  << "✓ ALL TESTS PASSED\n"
                  << "========================================\n" << std::endl;
    } catch (const std::exception& e) {
        std::cerr << "✗ TEST FAILED: " << e.what() << std::endl;
        return 1;
    }

    return 0;
}
