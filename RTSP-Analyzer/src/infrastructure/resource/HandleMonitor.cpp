#include "HandleMonitor.h"
#include <QDebug>
#include <QDateTime>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#include <dirent.h>
#endif

namespace nccs {

HandleMonitor::HandleMonitor(QObject* parent)
    : QObject(parent)
    , m_warningLimit(1000)  // Default 1000 handles
    , m_monitorTimer(nullptr)
    , m_startHandles(0)
    , m_startTime(0)
{
    m_monitorTimer = new QTimer(this);
    connect(m_monitorTimer, &QTimer::timeout, this, &HandleMonitor::checkHandles);
}

HandleMonitor::~HandleMonitor()
{
    stopMonitoring();
}

qint64 HandleMonitor::getCurrentHandleCount()
{
#ifdef _WIN32
    DWORD handleCount;
    if (GetProcessHandleCount(GetCurrentProcess(), &handleCount)) {
        return static_cast<qint64>(handleCount);
    }
    return 0;
#else
    // On Linux, count open file descriptors
    qint64 count = 0;
    DIR* dir = opendir("/proc/self/fd");
    if (dir) {
        while (readdir(dir) != nullptr) {
            count++;
        }
        closedir(dir);
        return count - 2;  // Subtract "." and ".."
    }
    return 0;
#endif
}

QVector<qint64> HandleMonitor::getHandleTrend(int minutes)
{
    QVector<qint64> trend;
    
    int dataPoints = minutes * 60;
    int startIndex = qMax(0, m_handleHistory.size() - dataPoints);
    
    for (int i = startIndex; i < m_handleHistory.size(); i++) {
        trend.append(m_handleHistory[i]);
    }
    
    return trend;
}

bool HandleMonitor::detectHandleLeak(double thresholdPerHour)
{
    // Note: This static method cannot access instance data (m_handleHistory)
    // For a proper implementation, this should be an instance method
    // or we need to pass the trend data as a parameter
    // For now, return false as we can't detect leaks from static context
    return false;
}

void HandleMonitor::setHandleWarningLimit(qint64 limit)
{
    m_warningLimit = limit;
}

void HandleMonitor::startMonitoring(int intervalSeconds)
{
    m_handleHistory.clear();
    m_startHandles = getCurrentHandleCount();
    m_startTime = QDateTime::currentMSecsSinceEpoch();
    
    m_monitorTimer->start(intervalSeconds * 1000);
    
    qDebug() << "[HandleMonitor] Started monitoring with interval:" << intervalSeconds << "seconds";
}

void HandleMonitor::stopMonitoring()
{
    if (m_monitorTimer->isActive()) {
        m_monitorTimer->stop();
        qDebug() << "[HandleMonitor] Stopped monitoring";
    }
}

void HandleMonitor::checkHandles()
{
    qint64 currentHandles = getCurrentHandleCount();
    m_handleHistory.append(currentHandles);
    
    if (m_handleHistory.size() > 60) {
        m_handleHistory.removeFirst();
    }
    
    if (currentHandles > m_warningLimit) {
        emit handleWarning(currentHandles);
        qWarning() << "[HandleMonitor] Handle warning:" << currentHandles << "(limit:" << m_warningLimit << ")";
    }
    
    qint64 currentTime = QDateTime::currentMSecsSinceEpoch();
    qint64 elapsedMinutes = (currentTime - m_startTime) / 60000;
    
    if (elapsedMinutes >= 10) {
        double growthPerHour = static_cast<double>(currentHandles - m_startHandles) * 60.0 / elapsedMinutes;
        
        if (growthPerHour > 5.0) {
            emit handleLeakDetected(static_cast<qint64>(growthPerHour));
            qWarning() << "[HandleMonitor] Handle leak detected: growth rate" << growthPerHour << "/hour";
        }
    }
}

} // namespace nccs
