#include "JitterCalculator.h"
#include <QDebug>

namespace nccs {

JitterCalculator::JitterCalculator()
    : m_jitter(0.0)
    , m_lastRtpTimestamp(0)
    , m_lastArrivalTimeMs(0)
    , m_initialized(false)
{
}

void JitterCalculator::update(uint32_t rtpTimestamp, uint64_t arrivalTimeMs)
{
    if (!m_initialized) {
        m_lastRtpTimestamp = rtpTimestamp;
        m_lastArrivalTimeMs = arrivalTimeMs;
        m_initialized = true;
        return;
    }

    // Calculate arrival time difference in milliseconds
    double arrivalDiff = static_cast<double>(arrivalTimeMs - m_lastArrivalTimeMs);
    
    // Calculate RTP timestamp difference in milliseconds
    // RTP timestamp is in 90kHz, so divide by 90 to get milliseconds
    double rtpDiff = rtpToMs(rtpTimestamp) - rtpToMs(m_lastRtpTimestamp);
    
    // Calculate D(i-1,i) = (Ri - Ri-1) - (Si - Si-1)
    double D = arrivalDiff - rtpDiff;
    
    // Update jitter using RFC 3550 formula: J(i) = J(i-1) + (|D| - J(i-1)) / 16
    m_jitter = m_jitter + (std::abs(D) - m_jitter) / 16.0;
    
    // Update last values
    m_lastRtpTimestamp = rtpTimestamp;
    m_lastArrivalTimeMs = arrivalTimeMs;
}

double JitterCalculator::getJitterMs() const
{
    return m_jitter;
}

void JitterCalculator::reset()
{
    m_jitter = 0.0;
    m_lastRtpTimestamp = 0;
    m_lastArrivalTimeMs = 0;
    m_initialized = false;
}

bool JitterCalculator::isInitialized() const
{
    return m_initialized;
}

double JitterCalculator::rtpToMs(uint32_t rtpTimestamp)
{
    // Convert RTP timestamp (90kHz) to milliseconds
    return static_cast<double>(rtpTimestamp) / 90.0;
}

} // namespace nccs
