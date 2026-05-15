#include "TSharkProcessRunner.h"

namespace nccs {

bool TSharkProcessRunner::start(QProcess* process,
                                const QString& program,
                                const QStringList& arguments,
                                QString* error)
{
    if (!process) {
        if (error) {
            *error = "Invalid QProcess";
        }
        return false;
    }

    process->start(program, arguments);
    if (!process->waitForStarted()) {
        if (error) {
            *error = "Failed to start process at: " + program;
        }
        return false;
    }

    return true;
}

void TSharkProcessRunner::stop(QProcess* process, int terminateTimeoutMs, int killTimeoutMs)
{
    if (!process || process->state() == QProcess::NotRunning) {
        return;
    }

    process->terminate();
    if (!process->waitForFinished(terminateTimeoutMs)) {
        process->kill();
        process->waitForFinished(killTimeoutMs);
    }
}

} // namespace nccs
