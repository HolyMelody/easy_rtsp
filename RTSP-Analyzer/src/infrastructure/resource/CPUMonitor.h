#pragma once

#include <QObject>
#include <QVector>
#include <QTimer>

namespace nccs {

class CPUMonitor : public QObject
{
    Q_OBJECT

public:
    CPUMonitor(QObject* parent = nullptr);
    ~CPUMonitor() override;
    
    // Get current CPU usage (0-100%)
    static double getCurrentCPUUsage();
    
    // Get CPU usage trend (last N minutes)
    QVector<double> getCPUTrend(int minutes);
    
    // Check if CPU is overloaded
    static bool isOverloaded(double threshold = 80.0);
    
    // Set CPU warning limit (0-100%)
    void setCPUWarningLimit(double limit);
    
    // Start monitoring with interval in seconds
    void startMonitoring(int intervalSeconds = 60);
    
    // Stop monitoring
    void stopMonitoring();
    
    // Check CPU and emit warning if needed
    void checkCPU();

signals:
    void cpuWarning(double currentUsage);
    void cpuOverloadDetected(double currentUsage);

private:
    double m_warningLimit;
    QTimer* m_monitorTimer;
    QVector<double> m_cpuHistory;
};

} // namespace nccs
