#pragma once

#include <QObject>
#include <QVector>
#include <QTimer>
#include <cstdint>

namespace nccs {

class HandleMonitor : public QObject
{
    Q_OBJECT

public:
    HandleMonitor(QObject* parent = nullptr);
    ~HandleMonitor() override;
    
    // Get current handle count
    static qint64 getCurrentHandleCount();
    
    // Get handle count trend (last N minutes)
    QVector<qint64> getHandleTrend(int minutes);
    
    // Detect handle leak (growth rate per hour)
    static bool detectHandleLeak(double thresholdPerHour = 5.0);
    
    // Set handle warning limit
    void setHandleWarningLimit(qint64 limit);
    
    // Start monitoring with interval in seconds
    void startMonitoring(int intervalSeconds = 60);
    
    // Stop monitoring
    void stopMonitoring();
    
    // Check handles and emit warning if needed
    void checkHandles();

signals:
    void handleWarning(qint64 currentCount);
    void handleLeakDetected(qint64 growthPerHour);

private:
    qint64 m_warningLimit;
    QTimer* m_monitorTimer;
    QVector<qint64> m_handleHistory;
    qint64 m_startHandles;
    qint64 m_startTime;
};

} // namespace nccs
