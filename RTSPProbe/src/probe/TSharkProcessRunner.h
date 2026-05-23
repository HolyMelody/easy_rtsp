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
    // tshark on Windows is a console app with no message loop, so terminate()
    // (sends WM_CLOSE) is effectively a no-op and the terminate wait always
    // expires. Keep both timeouts short so client disconnect cleanup completes
    // well within the Hub's 1.5s kill window.
    static void stop(QProcess* process, int terminateTimeoutMs = 500, int killTimeoutMs = 500);
};

} // namespace nccs
