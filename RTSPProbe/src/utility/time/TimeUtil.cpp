#include "utility/time/TimeUtil.h"

#include <chrono>
#include <iomanip>
#include <sstream>

namespace nccs {

std::string TimeUtil::NowString() {
    const auto now = std::chrono::system_clock::now();
    std::time_t nowTimeT = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &nowTimeT);
#else
    localtime_r(&nowTimeT, &tm);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
    return oss.str();
}

}  // namespace nccs

