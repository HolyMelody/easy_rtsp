#pragma once

#include <QProcess>
#include <QString>
#include <QStringList>

namespace nccs {

class TSharkProcessRunner {
public:
    static bool start(QProcess* process,
                      const QString& program,
                      const QStringList& arguments,
                      QString* error = nullptr);
    static void stop(QProcess* process, int terminateTimeoutMs = 3000, int killTimeoutMs = 1000);
};

} // namespace nccs
