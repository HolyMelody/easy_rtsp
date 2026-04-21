#include <QApplication>
#include <QStyleFactory>
#include <QDir>
#include <QMessageBox>
#include <QLoggingCategory>

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#endif

#include "ui/qt/RTSPAnalysisPage.h"

using namespace nccs;

int main(int argc, char* argv[])
{
    // Configure console output for Windows
#ifdef _WIN32
    // Attach to parent console if exists
    if (AttachConsole(ATTACH_PARENT_PROCESS) || AllocConsole()) {
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
        SetConsoleOutputCP(CP_UTF8);
    }
#endif

    QApplication app(argc, argv);

    // Enable qDebug output to console
    QLoggingCategory::setFilterRules("*.debug=true;qt.*.debug=false");

    // Set application information
    QApplication::setApplicationName("RTSP Analyzer");
    QApplication::setApplicationVersion("1.0.0");
    QApplication::setOrganizationName("NCCS");

    // Use system default style
    app.setStyle(QStyleFactory::create("WindowsVista"));

    // Create and show main window
    RTSPAnalysisPage analysisPage;
    analysisPage.setWindowTitle("RTSP Protocol Analyzer");
    analysisPage.resize(1600, 1000);
    analysisPage.show();

    return app.exec();
}
