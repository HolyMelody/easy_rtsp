#include "infrastructure/logging/Logger.h"

#include <filesystem>
#include <iomanip>
#include <iostream>
#include <sstream>

namespace nccs {

namespace {
std::string GetTimestamp() {
    const auto now = std::chrono::system_clock::now();
    std::time_t nowTimeT = std::chrono::system_clock::to_time_t(now);
    std::tm tmBuffer{};
#ifdef _WIN32
    localtime_s(&tmBuffer, &nowTimeT);
#else
    localtime_r(&nowTimeT, &tmBuffer);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tmBuffer, "%Y-%m-%d %H:%M:%S");
    return oss.str();
}
}  // namespace

Logger::Logger(std::string logFilePath) {
    std::filesystem::path path{logFilePath};
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path());
    }
    m_stream.open(path, std::ios::out | std::ios::app);
}

Logger::~Logger() {
    if (m_stream.is_open()) {
        m_stream.flush();
        m_stream.close();
    }
}

void Logger::Info(const std::string& message) {
    Write("INFO", message);
}

void Logger::Warn(const std::string& message) {
    Write("WARN", message);
}

void Logger::Error(const std::string& message) {
    Write("ERROR", message);
}

void Logger::Write(const std::string& level, const std::string& message) {
    std::lock_guard<std::mutex> lock{m_mutex};
    const auto timestamp = GetTimestamp();
    if (m_stream.is_open()) {
        m_stream << "[" << timestamp << "] [" << level << "] " << message << '\n';
    }
    std::cout << "[" << level << "] " << message << '\n';
}

}  // namespace nccs

