#include "MemoryMonitor.h"
#include <QDebug>
#include <QDateTime>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace nccs {

MemoryMonitor::MemoryMonitor(QObject* parent)
    : QObject(parent)
    , m_warningLimit(2000)  // Default 2GB
    , m_monitorTimer(nullptr)
    , m_startMemory(0)
    , m_startTime(0)
{
    m_monitorTimer = new QTimer(this);
    connect(m_monitorTimer, &QTimer::timeout, this, &MemoryMonitor::checkMemory);
}

MemoryMonitor::~MemoryMonitor()
{
    stopMonitoring();
}

qint64 MemoryMonitor::getCurrentMemoryMB()
{
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc;
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return static_cast<qint64>(pmc.WorkingSetSize) / 1024 / 1024;
    }
    return 0;
#else
    struct rusage usage;
    if (getrusage(RUSAGE_SELF, &usage) == 0) {
        return static_cast<qint64>(usage.ru_maxrss) / 1024;  // Linux returns in KB
    }
    return 0;
#endif
}

QVector<qint64> MemoryMonitor::getMemoryTrend(int minutes)
{
    QVector<qint64> trend;
    
    // Calculate how many data points we need
    int dataPoints = minutes * 60;  // Assuming 1-second interval
    
    // Return the last N data points
    int startIndex = qMax(0, m_memoryHistory.size() - dataPoints);
    for (int i = startIndex; i < m_memoryHistory.size(); i++) {
        trend.append(m_memoryHistory[i]);
    }
    
    return trend;
}

bool MemoryMonitor::detectMemoryLeak(double thresholdMBPerHour)
{
    // Note: This static method cannot access instance data (m_memoryHistory)
    // For a proper implementation, this should be an instance method
    // or we need to pass the trend data as a parameter
    // For now, return false as we can't detect leaks from static context
    return false;
}

void MemoryMonitor::setMemoryWarningLimit(qint64 limitMB)
{
    m_warningLimit = limitMB;
}

void MemoryMonitor::startMonitoring(int intervalSeconds)
{
    // Reset history
    m_memoryHistory.clear();
    m_startMemory = getCurrentMemoryMB();
    m_startTime = QDateTime::currentMSecsSinceEpoch();
    
    // Start timer
    m_monitorTimer->start(intervalSeconds * 1000);
    
    qDebug() << "[MemoryMonitor] Started monitoring with interval:" << intervalSeconds << "seconds";
}

void MemoryMonitor::stopMonitoring()
{
    if (m_monitorTimer->isActive()) {
        m_monitorTimer->stop();
        qDebug() << "[MemoryMonitor] Stopped monitoring";
    }
}

void MemoryMonitor::checkMemory()
{
    qint64 currentMem = getCurrentMemoryMB();
    m_memoryHistory.append(currentMem);
    
    // Keep only last 1 hour of data (assuming 60-second interval)
    if (m_memoryHistory.size() > 60) {
        m_memoryHistory.removeFirst();
    }
    
    // Check warning limit
    if (currentMem > m_warningLimit) {
        emit memoryWarning(currentMem);
        qWarning() << "[MemoryMonitor] Memory warning:" << currentMem << "MB (limit:" << m_warningLimit << "MB)";
    }
    
    // Check for memory leak
    qint64 currentTime = QDateTime::currentMSecsSinceEpoch();
    qint64 elapsedMinutes = (currentTime - m_startTime) / 60000;
    
    if (elapsedMinutes >= 10) {  // At least 10 minutes of data
        double growthMBPerHour = static_cast<double>(currentMem - m_startMemory) * 60.0 / elapsedMinutes;
        
        if (growthMBPerHour > 10.0) {
            emit memoryLeakDetected(static_cast<qint64>(growthMBPerHour));
            qWarning() << "[MemoryMonitor] Memory leak detected: growth rate" << growthMBPerHour << "MB/hour";
        }
    }
}

} // namespace nccs
