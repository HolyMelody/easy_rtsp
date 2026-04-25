#pragma once

#include <chrono>
#include <fstream>
#include <mutex>
#include <string>

namespace nccs {

class Logger {
public:
    explicit Logger(std::string logFilePath = "logs/rhxcam-manager.log");
    ~Logger();

    void Info(const std::string& message);
    void Warn(const std::string& message);
    void Error(const std::string& message);

private:
    void Write(const std::string& level, const std::string& message);

    std::ofstream m_stream;
    std::mutex m_mutex;
};

}  // namespace nccs

