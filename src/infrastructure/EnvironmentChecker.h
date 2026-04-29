#pragma once

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QProcess>
#include <QFile>
#include "analysis/AnalysisSessionManager.h"

namespace nccs {

class EnvironmentChecker : public QObject
{
    Q_OBJECT

public:
    explicit EnvironmentChecker(AnalysisSessionManager* sessionManager, QObject* parent = nullptr);
    ~EnvironmentChecker() override;

    void startMonitoring();
    void stopMonitoring();
    void checkNow();

private slots:
    void onTick();

private:
    void checkTShark();
    void checkNpcap();
    void checkProbeService();
    void checkInterfaces();

    AnalysisSessionManager* m_sessionManager;
    QTimer* m_timer;
    EnvironmentStatus m_currentStatus;

public:
    static EnvironmentStatus checkAll();
};

} // namespace nccs

