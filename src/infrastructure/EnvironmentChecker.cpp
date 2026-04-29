#include "EnvironmentChecker.h"
#include <QProcess>
#include <QFile>
#include <QDebug>
#include <QNetworkInterface>

#ifdef Q_OS_WIN
#include <winsock2.h>
#include <iphlpapi.h>
#pragma comment(lib, "IPHLPAPI.lib")
#endif

#include <QFileInfo>

namespace nccs {

EnvironmentStatus EnvironmentChecker::checkAll()
{
    EnvironmentStatus status;
    
    // Check TShark
    QStringList commonPaths = {
        "C:/Program Files/Wireshark/tshark.exe",
        "C:/Program Files (x86)/Wireshark/tshark.exe",
        "D:/Program Files/Wireshark/tshark.exe",
        "E:/Program Files/Wireshark/tshark.exe"
    };
    
    for (const QString& path : commonPaths) {
        if (QFile::exists(path)) {
            status.tsharkAvailable = true;
            // Simplified version check for static call
            status.tsharkVersion = "Found"; 
            break;
        }
    }

    // Check Npcap
    QStringList pcapDlls = {
        "C:/Windows/System32/Packet.dll",
        "C:/Windows/System32/wpcap.dll"
    };
    for (const QString& dll : pcapDlls) {
        if (QFile::exists(dll)) {
            status.npcapAvailable = true;
            break;
        }
    }

    // Check interfaces
    for (const auto& iface : QNetworkInterface::allInterfaces()) {
        if (iface.flags().testFlag(QNetworkInterface::IsUp)) {
            status.activeInterfaces << iface.humanReadableName();
        }
    }

    return status;
}

EnvironmentChecker::EnvironmentChecker(AnalysisSessionManager* sessionManager, QObject* parent)
    : QObject(parent)
    , m_sessionManager(sessionManager)
    , m_timer(new QTimer(this))
{
    m_timer->setInterval(3000); // 3 seconds interval
    connect(m_timer, &QTimer::timeout, this, &EnvironmentChecker::onTick);
}

EnvironmentChecker::~EnvironmentChecker()
{
    stopMonitoring();
}

void EnvironmentChecker::startMonitoring()
{
    checkNow();
    m_timer->start();
}

void EnvironmentChecker::stopMonitoring()
{
    m_timer->stop();
}

void EnvironmentChecker::checkNow()
{
    onTick();
}

void EnvironmentChecker::onTick()
{
    checkTShark();
    checkNpcap();
    checkProbeService();
    checkInterfaces();

    if (m_sessionManager) {
        m_sessionManager->updateEnvironmentStatus(m_currentStatus);
    }
}

void EnvironmentChecker::checkTShark()
{
    QStringList commonPaths = {
        "C:/Program Files/Wireshark/tshark.exe",
        "C:/Program Files (x86)/Wireshark/tshark.exe",
        "D:/Program Files/Wireshark/tshark.exe",
        "E:/Program Files/Wireshark/tshark.exe"
    };
    
    m_currentStatus.tsharkAvailable = false;
    for (const QString& path : commonPaths) {
        if (QFile::exists(path)) {
            m_currentStatus.tsharkAvailable = true;
            m_currentStatus.tsharkVersion = "Found (checking version...)";
            
            static bool versionChecked = false;
            if (!versionChecked) {
                // Use a non-blocking way to get version
                QProcess* proc = new QProcess();
                connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), [this, proc](int exitCode){
                    if (exitCode == 0) {
                        QString output = QString::fromLocal8Bit(proc->readAllStandardOutput());
                        m_currentStatus.tsharkVersion = output.split("\n").first().trimmed();
                        m_sessionManager->updateEnvironmentStatus(m_currentStatus);
                    }
                    proc->deleteLater();
                });
                proc->start(path, {"-v"});
                versionChecked = true;
            }
            break;
        }
    }
}

void EnvironmentChecker::checkNpcap()
{
    QStringList pcapDlls = {
        "C:/Windows/System32/Packet.dll",
        "C:/Windows/System32/wpcap.dll",
        "C:/Windows/SysWOW64/Packet.dll",
        "C:/Windows/SysWOW64/wpcap.dll"
    };

    m_currentStatus.npcapAvailable = false;
    for (const QString& dll : pcapDlls) {
        if (QFile::exists(dll)) {
            m_currentStatus.npcapAvailable = true;
            break;
        }
    }
}

void EnvironmentChecker::checkProbeService()
{
    // Simplified: in real app, we might check if a process is running 
    // or if a socket can be opened on the probe port.
    // For now, let's assume it's true if the probe client says it's connected
    // But since this is a separate checker, we'll leave it for linkage later.
    m_currentStatus.probeServiceAvailable = false; 
}

void EnvironmentChecker::checkInterfaces()
{
    m_currentStatus.activeInterfaces.clear();
    
#ifdef Q_OS_WIN
    ULONG bufLen = 15000;
    PIP_ADAPTER_ADDRESSES pAddresses = (IP_ADAPTER_ADDRESSES*)malloc(bufLen);
    
    if (GetAdaptersAddresses(AF_UNSPEC, GAA_FLAG_INCLUDE_PREFIX, NULL, pAddresses, &bufLen) == NO_ERROR) {
        for (PIP_ADAPTER_ADDRESSES pCurrAddresses = pAddresses; pCurrAddresses != NULL; pCurrAddresses = pCurrAddresses->Next) {
            if (pCurrAddresses->OperStatus == IfOperStatusUp) {
                QString name = QString::fromWCharArray(pCurrAddresses->FriendlyName);
                m_currentStatus.activeInterfaces << name;
                
                // PPS monitoring logic (simplified)
                // In a full implementation, we would compare pCurrAddresses->InOctets across intervals
                m_currentStatus.interfacePPS[name] = 0.0; // Placeholder
            }
        }
    }
    free(pAddresses);
#else
    for (const auto& interface : QNetworkInterface::allInterfaces()) {
        if (interface.flags().testFlag(QNetworkInterface::IsUp)) {
            m_currentStatus.activeInterfaces << interface.humanReadableName();
        }
    }
#endif
}

} // namespace nccs
