#pragma once

#include "interface/dtos/DeviceInfoDTO.h"

#include <atomic>
#include <thread>

namespace nccs {

class ConnectionMonitor {
public:
    ConnectionMonitor();
    ~ConnectionMonitor();

    void StartMonitoring(DeviceList devices);
    void Stop();

private:
    void MonitorLoop(DeviceList devices);

    std::atomic<bool> m_running{false};
    std::thread m_worker;
};

}  // namespace nccs

