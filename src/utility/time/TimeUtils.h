#pragma once

#include <cstdint>
#include <chrono>

namespace nccs {

class TimeUtils
{
public:
    // RTP timestamp to system time conversion
    // RTP timestamp is in 90kHz (90000 ticks per second)
    static uint64_t rtpToSystemTime(uint32_t rtpTimestamp);
    
    // System time to RTP timestamp conversion
    static uint32_t systemToRtpTime(uint64_t systemTimeMs);
    
    // NTP timestamp to Unix timestamp conversion
    // NTP epoch is 1900-01-01, Unix epoch is 1970-01-01
    // Difference: 2208988800 seconds
    static uint64_t ntpToUnixTime(uint64_t ntpTimestamp);
    static uint64_t unixToNtpTime(uint64_t unixTimestamp);
    
    // Get current monotonic time in milliseconds
    // Monotonic clock is not affected by system time adjustments
    static uint64_t getMonotonicTimeMs();
    
    // Get current system time in milliseconds since Unix epoch
    static uint64_t getSystemTimeMs();
    
    // Check for clock rollback (if current time < last time)
    static bool detectClockRollback(uint64_t lastTimeMs);
    
    // Calculate time difference with wrap-around handling
    static int64_t calculateTimeDiff(uint32_t current, uint32_t previous, uint32_t max = UINT32_MAX);
};

} // namespace nccs
