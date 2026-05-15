#pragma once

#include <QObject>
#include <QVector>
#include <QTimer>
#include <cstdint>

namespace nccs {

class MemoryMonitor : public QObject
{
    Q_OBJECT

public:
    MemoryMonitor(QObject* parent = nullptr);
    ~MemoryMonitor() override;
    
    // Get current memory usage in MB
    static qint64 getCurrentMemoryMB();
    
    // Get memory usage trend (last N minutes)
    QVector<qint64> getMemoryTrend(int minutes);
    
    // Detect memory leak (growth rate in MB per hour)
    static bool detectMemoryLeak(double thresholdMBPerHour = 10.0);
    
    // Set memory warning limit in MB
    void setMemoryWarningLimit(qint64 limitMB);
    
    // Start monitoring with interval in seconds
    void startMonitoring(int intervalSeconds = 60);
    
    // Stop monitoring
    void stopMonitoring();
    
    // Check memory and emit warning if needed
    void checkMemory();

signals:
    void memoryWarning(qint64 currentMB);
    void memoryLeakDetected(qint64 growthMBPerHour);

private:
    qint64 m_warningLimit;
    QTimer* m_monitorTimer;
    QVector<qint64> m_memoryHistory;
    qint64 m_startMemory;
    qint64 m_startTime;
};

} // namespace nccs
