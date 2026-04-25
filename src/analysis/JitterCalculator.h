#pragma once

#include <cstdint>
#include <cmath>

namespace nccs {

/**
 * RFC 3550 Jitter Calculator
 * 
 * Implements the RTP jitter calculation algorithm as specified in RFC 3550 section 6.4.1:
 * J(i) = J(i-1) + (|D(i-1,i)| - J(i-1)) / 16
 * 
 * where D(i-1,i) = (Ri - Ri-1) - (Si - Si-1)
 * - Ri: arrival time of packet i (in milliseconds)
 * - Si: RTP timestamp of packet i (converted to milliseconds)
 */
class JitterCalculator
{
public:
    JitterCalculator();
    ~JitterCalculator() = default;
    
    // Update jitter with new packet
    // rtpTimestamp: RTP timestamp from the packet (90kHz)
    // arrivalTimeMs: Arrival time in milliseconds (monotonic clock)
    void update(uint32_t rtpTimestamp, uint64_t arrivalTimeMs);
    
    // Get current jitter in milliseconds
    double getJitterMs() const;
    
    // Reset calculator state
    void reset();
    
    // Check if calculator has been initialized (at least one packet received)
    bool isInitialized() const;

private:
    double m_jitter;              // Current jitter value in milliseconds
    uint32_t m_lastRtpTimestamp;  // Last RTP timestamp received
    uint64_t m_lastArrivalTimeMs; // Last arrival time in milliseconds
    bool m_initialized;          // Whether at least one packet has been received
    
    // Convert RTP timestamp (90kHz) to milliseconds
    static double rtpToMs(uint32_t rtpTimestamp);
};

} // namespace nccs
