#pragma once

#include <string>
#include <fstream>
#include <mutex>
#include <memory>

namespace nccs {

class FileLogger
{
public:
    static FileLogger& instance();
    
    void log(const std::string& message);
    void logError(const std::string& error);
    void logWarning(const std::string& warning);
    void logInfo(const std::string& info);
    
private:
    FileLogger();
    ~FileLogger();
    
    void writeToFile(const std::string& message);
    
    std::ofstream m_logFile;
    std::mutex m_mutex;
};

#define LOG(msg) nccs::FileLogger::instance().log(msg)
#define LOG_ERROR(msg) nccs::FileLogger::instance().logError(msg)
#define LOG_WARNING(msg) nccs::FileLogger::instance().logWarning(msg)
#define LOG_INFO(msg) nccs::FileLogger::instance().logInfo(msg)

} // namespace nccs
