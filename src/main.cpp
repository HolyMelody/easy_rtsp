#include <QApplication>
#include <QStyleFactory>
#include <QDir>
#include <QMessageBox>

#include "ui/qt/RTSPAnalysisPage.h"

using namespace nccs;

int main(int argc, char* argv[])
{
    QApplication app(argc, argv);
    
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
