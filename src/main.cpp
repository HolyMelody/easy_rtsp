#include <QApplication>
#include <QStyleFactory>
#include <QDir>
#include <QMessageBox>
#include <QLoggingCategory>
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QMutex>
#include <QCommandLineParser>

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#endif

#include "ui/qt/RTSPAnalysisPage.h"
#include "analysis/RTSPDataModels.h"
#include "analysis/NALUParser.h"

using namespace nccs;

// Global file for logging
QFile* g_logFile = nullptr;
QTextStream* g_logStream = nullptr;
QMutex g_logMutex;

void customMessageHandler(QtMsgType type, const QMessageLogContext& context, const QString& msg)
{
    Q_UNUSED(type);
    Q_UNUSED(context);

    QMutexLocker locker(&g_logMutex);
    QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss.zzz");
    QString logMsg = QString("[%1] %2\n").arg(timestamp, msg);

    // Write to console
    fprintf(stderr, "%s", logMsg.toUtf8().constData());
    fflush(stderr);

    // Write to file
    if (g_logFile && g_logStream) {
        *g_logStream << logMsg;
        g_logStream->flush();
    }
}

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

    // Setup file logging
    QString logPath = "rtsp_analyzer.log";
    g_logFile = new QFile(logPath);
    if (g_logFile->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text)) {
        g_logStream = new QTextStream(g_logFile);
        qInstallMessageHandler(customMessageHandler);
        qDebug() << "[Main] Logging initialized, log file:" << logPath;
    } else {
        qWarning() << "[Main] Failed to open log file:" << logPath;
        delete g_logFile;
        g_logFile = nullptr;
    }

    QApplication app(argc, argv);

    // Register custom types for cross-thread signal/slot delivery
    // Without this, queued connections crash when passing these types
    qRegisterMetaType<nccs::SDPInfo>("nccs::SDPInfo");
    qRegisterMetaType<nccs::SDPMediaDesc>("nccs::SDPMediaDesc");
    qRegisterMetaType<nccs::RTPStats>("nccs::RTPStats");
    qRegisterMetaType<nccs::Anomaly>("nccs::Anomaly");
    qRegisterMetaType<nccs::CodecScore>("nccs::CodecScore");
    qRegisterMetaType<nccs::GOPMetrics>("nccs::GOPMetrics");
    qRegisterMetaType<nccs::NALUInfo>("nccs::NALUInfo");
    qRegisterMetaType<nccs::StreamMetadata>("nccs::StreamMetadata");
    qRegisterMetaType<nccs::SignalingRecord>("nccs::SignalingRecord");

    QCommandLineParser parser;
    parser.setApplicationDescription("RTSP Protocol Analyzer");
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption urlOption(QStringList() << "u" << "url", "RTSP URL to auto-start", "url");
    parser.addOption(urlOption);
    parser.process(app);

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
    analysisPage.resize(1800, 1100);
    analysisPage.show();

    if (parser.isSet(urlOption)) {
        analysisPage.startWithUrl(parser.value(urlOption));
    }

    int result = app.exec();

    // Cleanup logging
    if (g_logStream) {
        g_logStream->flush();
        delete g_logStream;
        g_logStream = nullptr;
    }
    if (g_logFile) {
        g_logFile->close();
        delete g_logFile;
        g_logFile = nullptr;
    }

    return result;
}
