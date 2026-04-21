#include "CPUMonitor.h"
#include <QDebug>
#include <QDateTime>
#include <QFile>

#ifdef _WIN32
#include <windows.h>
#endif

namespace nccs {

#ifdef _WIN32
static ULONGLONG fileTimeToULL(const FILETIME& ft)
{
    return (static_cast<ULONGLONG>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}
#endif

#ifndef _WIN32
#include <sys/time.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

CPUMonitor::CPUMonitor(QObject* parent)
    : QObject(parent)
    , m_warningLimit(80.0)
    , m_monitorTimer(nullptr)
{
    m_monitorTimer = new QTimer(this);
    connect(m_monitorTimer, &QTimer::timeout, this, &CPUMonitor::checkCPU);
}

CPUMonitor::~CPUMonitor()
{
    stopMonitoring();
}

double CPUMonitor::getCurrentCPUUsage()
{
#ifdef _WIN32
    static FILETIME prevIdleTime, prevKernelTime, prevUserTime;
    FILETIME idleTime, kernelTime, userTime;
    
    if (GetSystemTimes(&idleTime, &kernelTime, &userTime)) {
        // Calculate CPU usage
        ULONGLONG idleDiff = fileTimeToULL(idleTime) - fileTimeToULL(prevIdleTime);
        ULONGLONG kernelDiff = fileTimeToULL(kernelTime) - fileTimeToULL(prevKernelTime);
        ULONGLONG userDiff = fileTimeToULL(userTime) - fileTimeToULL(prevUserTime);
        
        ULONGLONG totalDiff = kernelDiff + userDiff;
        
        if (totalDiff > 0) {
            double cpuUsage = 100.0 * (1.0 - static_cast<double>(idleDiff) / static_cast<double>(totalDiff));
            
            prevIdleTime = idleTime;
            prevKernelTime = kernelTime;
            prevUserTime = userTime;
            
            return cpuUsage;
        }
    }
    
    return 0.0;
#else
    static qint64 prevTotalTime = 0;
    static qint64 prevIdleTime = 0;
    
    QFile file("/proc/stat");
    if (file.open(QIODevice::ReadOnly)) {
        QByteArray line = file.readLine();
        file.close();
        
        QList<QByteArray> parts = line.split(' ');
        qint64 user = parts[1].toLongLong();
        qint64 nice = parts[2].toLongLong();
        qint64 system = parts[3].toLongLong();
        qint64 idle = parts[4].toLongLong();
        
        qint64 totalTime = user + nice + system + idle;
        
        if (prevTotalTime > 0) {
            qint64 totalDiff = totalTime - prevTotalTime;
            qint64 idleDiff = idle - prevIdleTime;
            
            if (totalDiff > 0) {
                double cpuUsage = 100.0 * (1.0 - static_cast<double>(idleDiff) / static_cast<double>(totalDiff));
                
                prevTotalTime = totalTime;
                prevIdleTime = idle;
                
                return cpuUsage;
            }
        }
        
        prevTotalTime = totalTime;
        prevIdleTime = idle;
    }
    
    return 0.0;
#endif
}

QVector<double> CPUMonitor::getCPUTrend(int minutes)
{
    QVector<double> trend;
    
    int dataPoints = minutes * 60;
    int startIndex = qMax(0, m_cpuHistory.size() - dataPoints);
    
    for (int i = startIndex; i < m_cpuHistory.size(); i++) {
        trend.append(m_cpuHistory[i]);
    }
    
    return trend;
}

bool CPUMonitor::isOverloaded(double threshold)
{
    return getCurrentCPUUsage() > threshold;
}

void CPUMonitor::setCPUWarningLimit(double limit)
{
    m_warningLimit = qBound(0.0, limit, 100.0);
}

void CPUMonitor::startMonitoring(int intervalSeconds)
{
    m_cpuHistory.clear();
    m_monitorTimer->start(intervalSeconds * 1000);
    
    qDebug() << "[CPUMonitor] Started monitoring with interval:" << intervalSeconds << "seconds";
}

void CPUMonitor::stopMonitoring()
{
    if (m_monitorTimer->isActive()) {
        m_monitorTimer->stop();
        qDebug() << "[CPUMonitor] Stopped monitoring";
    }
}

void CPUMonitor::checkCPU()
{
    double currentUsage = getCurrentCPUUsage();
    m_cpuHistory.append(currentUsage);
    
    if (m_cpuHistory.size() > 60) {
        m_cpuHistory.removeFirst();
    }
    
    if (currentUsage > m_warningLimit) {
        emit cpuWarning(currentUsage);
        qWarning() << "[CPUMonitor] CPU warning:" << currentUsage << "% (limit:" << m_warningLimit << "%)";
    }
    
    if (currentUsage > 90.0) {
        emit cpuOverloadDetected(currentUsage);
        qWarning() << "[CPUMonitor] CPU overload detected:" << currentUsage << "%";
    }
}

} // namespace nccs
