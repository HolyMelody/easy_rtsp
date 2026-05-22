#pragma once

#include <QString>
#include <QProcess>
#include <QFile>
#include <QStandardPaths>
#include <QDir>
#include <QSettings>

#ifdef _WIN32
#include <windows.h>
#include <shlobj.h>
#else
#include <unistd.h>
#endif

namespace nccs {

struct EnvironmentStatus {
    bool tsharkAvailable = false;
    QString tsharkPath;
    QString tsharkVersion;
    
    bool npcapAvailable = false;
    QString npcapVersion;
    
    bool isAdmin = false;
    bool ffmpegAvailable = true; // Core integrated

    bool allGatesPassed() const {
        return tsharkAvailable && npcapAvailable && isAdmin;
    }
};

class EnvironmentChecker {
public:
    static EnvironmentStatus checkAll() {
        EnvironmentStatus status;
        
        // 1. Check Admin
#ifdef _WIN32
        status.isAdmin = IsUserAnAdmin();
#else
        status.isAdmin = (getuid() == 0);
#endif

        // 2. Check TShark
        QStringList commonPaths = {
            "C:/Program Files/Wireshark/tshark.exe",
            "C:/Program Files (x86)/Wireshark/tshark.exe",
            "D:/Program Files/Wireshark/tshark.exe",
            "E:/Program Files/Wireshark/tshark.exe"
        };
        
        for (const QString& path : commonPaths) {
            if (QFile::exists(path)) {
                status.tsharkAvailable = true;
                status.tsharkPath = path;
                
                // Try to get version
                QProcess proc;
                proc.start(path, {"-v"});
                if (proc.waitForFinished(1000)) {
                    QString output = QString::fromLocal8Bit(proc.readAllStandardOutput());
                    if (output.contains("TShark")) {
                        status.tsharkVersion = output.split("\n").first().trimmed();
                    }
                }
                break;
            }
        }
        
        // 3. Check Npcap (looking for driver or DLL)
        // Usually installed in C:\Windows\System32\Packet.dll or wpcap.dll
        QStringList pcapDlls = {
            "C:/Windows/System32/Packet.dll",
            "C:/Windows/System32/wpcap.dll",
            "C:/Windows/SysWOW64/Packet.dll",
            "C:/Windows/SysWOW64/wpcap.dll"
        };

        for (const QString& dll : pcapDlls) {
            if (QFile::exists(dll)) {
                status.npcapAvailable = true;
                status.npcapVersion = "Detected";
                break;
            }
        }
        
        return status;
    }
};

} // namespace nccs
