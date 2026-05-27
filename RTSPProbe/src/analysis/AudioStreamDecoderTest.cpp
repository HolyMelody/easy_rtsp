/**
 * @file AudioStreamDecoderTest.cpp
 * @brief Unit test for AudioStreamDecoder
 *
 * This test verifies:
 * - Basic initialization and reset
 * - Audio stream info tracking
 * - Codec identification
 * - Packet loss detection
 */

#include "../src/analysis/AudioStreamDecoder.h"
#include <cassert>
#include <cstring>
#include <iostream>

using namespace nccs;

void testBasicInitialization() {
    std::cout << "Test: Basic Initialization... ";

    AudioStreamDecoder decoder;
    AudioStreamInfo info = decoder.getAudioStreamInfo();

    assert(info.codec == "Unknown");
    assert(info.sampleRate == 0);
    assert(info.channels == 0);
    assert(info.packetsReceived == 0);
    assert(info.packetsLost == 0);

    std::cout << "PASSED" << std::endl;
}

void testPacketLossDetection() {
    std::cout << "Test: Packet Loss Detection... ";

    AudioStreamDecoder decoder;

    // Simulate RTP packets with missing sequence numbers
    QByteArray payload(160, 0x00);  // Dummy PCMU payload

    // Add packet with seq 100
    decoder.addRtpPacket(payload, 0, 0, 100);

    // Add packet with seq 102 (missing 101)
    decoder.addRtpPacket(payload, 0, 160, 102);

    AudioStreamInfo info = decoder.getAudioStreamInfo();
    assert(info.packetsReceived == 2);
    assert(info.packetsLost == 1);  // One packet lost

    std::cout << "PASSED" << std::endl;
}

void testReset() {
    std::cout << "Test: Reset... ";

    AudioStreamDecoder decoder;

    QByteArray payload(160, 0x00);
    decoder.addRtpPacket(payload, 0, 0, 100);
    decoder.addRtpPacket(payload, 0, 160, 102);  // Simulate loss

    AudioStreamInfo info1 = decoder.getAudioStreamInfo();
    assert(info1.packetsReceived > 0);

    // Reset
    decoder.reset();

    AudioStreamInfo info2 = decoder.getAudioStreamInfo();
    assert(info2.codec == "Unknown");
    assert(info2.packetsReceived == 0);
    assert(info2.packetsLost == 0);

    std::cout << "PASSED" << std::endl;
}

void testCodecIdentification() {
    std::cout << "Test: Codec Identification... ";

    // Test PCMU (payload type 0)
    {
        AudioStreamDecoder decoder;
        QByteArray payload(160, 0x00);
        decoder.addRtpPacket(payload, 0, 0, 100);
        AudioStreamInfo info = decoder.getAudioStreamInfo();
        assert(info.payloadType == 0);
        assert(info.sampleRate == 8000);
    }

    // Test PCMA (payload type 8)
    {
        AudioStreamDecoder decoder;
        QByteArray payload(160, 0x00);
        decoder.addRtpPacket(payload, 8, 0, 100);
        AudioStreamInfo info = decoder.getAudioStreamInfo();
        assert(info.payloadType == 8);
        assert(info.sampleRate == 8000);
    }

    std::cout << "PASSED" << std::endl;
}

void testPcmBuffer() {
    std::cout << "Test: PCM Buffer Management... ";

    AudioStreamDecoder decoder;

    // Initial buffer should be empty
    QByteArray pcm1 = decoder.getPcmBuffer();
    assert(pcm1.isEmpty());

    // Clear should be safe on empty buffer
    decoder.clearPcmBuffer();
    QByteArray pcm2 = decoder.getPcmBuffer();
    assert(pcm2.isEmpty());

    std::cout << "PASSED" << std::endl;
}

int main() {
    std::cout << "=== AudioStreamDecoder Unit Tests ===" << std::endl;

    try {
        testBasicInitialization();
        testPacketLossDetection();
        testReset();
        testCodecIdentification();
        testPcmBuffer();

        std::cout << "\n=== All Tests PASSED ===" << std::endl;
        return 0;
    } catch (const std::exception& e) {
        std::cerr << "Test FAILED: " << e.what() << std::endl;
        return 1;
    }
}
