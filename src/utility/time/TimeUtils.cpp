#include "TimeUtils.h"
#include <QDebug>
#include <cmath>

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

namespace nccs {

uint64_t TimeUtils::rtpToSystemTime(uint32_t rtpTimestamp)
{
    // RTP timestamp is in 90kHz (90000 ticks per second)
    // Convert to milliseconds: (rtpTimestamp / 90000) * 1000
    return (static_cast<uint64_t>(rtpTimestamp) * 1000) / 90000;
}

uint32_t TimeUtils::systemToRtpTime(uint64_t systemTimeMs)
{
    // Convert milliseconds to RTP timestamp: (systemTimeMs * 90000) / 1000
    return static_cast<uint32_t>((systemTimeMs * 90000) / 1000);
}

uint64_t TimeUtils::ntpToUnixTime(uint64_t ntpTimestamp)
{
    // NTP epoch is 1900-01-01, Unix epoch is 1970-01-01
    // Difference: 2208988800 seconds (70 years)
    constexpr uint64_t NTP_UNIX_OFFSET = 2208988800ULL;
    
    if (ntpTimestamp <= NTP_UNIX_OFFSET) {
        return 0;
    }
    
    return ntpTimestamp - NTP_UNIX_OFFSET;
}

uint64_t TimeUtils::unixToNtpTime(uint64_t unixTimestamp)
{
    // Convert Unix timestamp to NTP timestamp
    constexpr uint64_t NTP_UNIX_OFFSET = 2208988800ULL;
    return unixTimestamp + NTP_UNIX_OFFSET;
}

uint64_t TimeUtils::getMonotonicTimeMs()
{
#ifdef _WIN32
    LARGE_INTEGER frequency, counter;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&counter);
    
    // Convert to milliseconds
    return static_cast<uint64_t>((counter.QuadPart * 1000) / frequency.QuadPart);
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return static_cast<uint64_t>(ts.tv_sec * 1000 + ts.tv_nsec / 1000000);
#endif
}

uint64_t TimeUtils::getSystemTimeMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()
    ).count();
}

bool TimeUtils::detectClockRollback(uint64_t lastTimeMs)
{
    uint64_t currentTime = getMonotonicTimeMs();
    return currentTime < lastTimeMs;
}

int64_t TimeUtils::calculateTimeDiff(uint32_t current, uint32_t previous, uint32_t max)
{
    if (current >= previous) {
        return static_cast<int64_t>(current - previous);
    } else {
        // Handle wrap-around
        return static_cast<int64_t>(current + max - previous);
    }
}

} // namespace nccs
