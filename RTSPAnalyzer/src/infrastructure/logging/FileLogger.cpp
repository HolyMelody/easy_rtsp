#include "FileLogger.h"
#include <chrono>
#include <iomanip>
#include <sstream>
#include <iostream>

namespace nccs {

FileLogger& FileLogger::instance()
{
    static FileLogger instance;
    return instance;
}

FileLogger::FileLogger()
{
    try {
        m_logFile.open("rtsp_analyzer_debug.log", std::ios::out | std::ios::app);
        if (m_logFile.is_open()) {
            m_logFile << "\n\n=== RTSP Analyzer Debug Log Started ===\n";
            m_logFile.flush();
        }
    } catch (...) {
        std::cerr << "Failed to open log file" << std::endl;
    }
}

FileLogger::~FileLogger()
{
    try {
        if (m_logFile.is_open()) {
            m_logFile << "=== RTSP Analyzer Debug Log Ended ===\n\n";
            m_logFile.close();
        }
    } catch (...) {
        // Ignore destructor exceptions
    }
}

void FileLogger::log(const std::string& message)
{
    writeToFile(message);
}

void FileLogger::logError(const std::string& error)
{
    writeToFile("[ERROR] " + error);
}

void FileLogger::logWarning(const std::string& warning)
{
    writeToFile("[WARNING] " + warning);
}

void FileLogger::logInfo(const std::string& info)
{
    writeToFile("[INFO] " + info);
}

void FileLogger::writeToFile(const std::string& message)
{
    try {
        std::lock_guard<std::mutex> lock(m_mutex);
        
        auto now = std::chrono::system_clock::now();
        auto time_t = std::chrono::system_clock::to_time_t(now);
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;
        
        std::tm tm;
#ifdef _WIN32
        localtime_s(&tm, &time_t);
#else
        localtime_r(&time_t, &tm);
#endif
        
        std::ostringstream oss;
        oss << std::put_time(&tm, "%Y-%m-%d %H:%M:%S");
        oss << "." << std::setfill('0') << std::setw(3) << ms.count();
        oss << " - " << message << "\n";
        
        if (m_logFile.is_open()) {
            m_logFile << oss.str();
            m_logFile.flush();
        }
        
        std::cout << oss.str();
    } catch (...) {
        std::cerr << "Failed to write to log file: " << message << std::endl;
    }
}

} // namespace nccs
