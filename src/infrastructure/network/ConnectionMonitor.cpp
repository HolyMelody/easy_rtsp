#include "infrastructure/network/ConnectionMonitor.h"

#include <chrono>
#include <iostream>

namespace nccs {

ConnectionMonitor::ConnectionMonitor() = default;

ConnectionMonitor::~ConnectionMonitor() {
    Stop();
}

void ConnectionMonitor::StartMonitoring(DeviceList devices) {
    Stop();
    m_running = true;
    m_worker = std::thread(&ConnectionMonitor::MonitorLoop, this, std::move(devices));
}

void ConnectionMonitor::Stop() {
    if (m_running.exchange(false) && m_worker.joinable()) {
        m_worker.join();
    }
}

void ConnectionMonitor::MonitorLoop(DeviceList devices) {
    while (m_running) {
        std::this_thread::sleep_for(std::chrono::seconds(5));
    }
}

}  // namespace nccs

