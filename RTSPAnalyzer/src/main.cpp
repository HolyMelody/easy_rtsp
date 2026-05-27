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
#include <QScreen>
#include <QTimer>

#ifdef _WIN32
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#endif

#include "ui/qt/RTSPAnalysisPage.h"
#include "ui/qt/UiTheme.h"
#include "ui/qt/ThemeManager.h"
#include "infrastructure/network/TSharkProcess.h"
#include "analysis/RTSPDataModels.h"
#include "analysis/NALUParser.h"

using namespace nccs;

// Global file for logging
QFile* g_logFile = nullptr;
QTextStream* g_logStream = nullptr;
QMutex g_logMutex;

void customMessageHandler(QtMsgType type, const QMessageLogContext& context, const QString& msg)
{
    Q_UNUSED(context);

    QMutexLocker locker(&g_logMutex);
    static quint64 messageCount = 0;
    ++messageCount;

    QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss.zzz");
    QString logMsg = QString("[%1] %2\n").arg(timestamp, msg);

    // Write to console
    fprintf(stderr, "%s", logMsg.toUtf8().constData());
    if (type != QtDebugMsg || messageCount % 100 == 0) {
        fflush(stderr);
    }

    // Write to file
    if (g_logFile && g_logStream) {
        *g_logStream << logMsg;
        if (type != QtDebugMsg || messageCount % 100 == 0) {
            g_logStream->flush();
        }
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
    qRegisterMetaType<nccs::TSharkPacket>("nccs::TSharkPacket");
    qRegisterMetaType<QVector<nccs::TSharkPacket>>("QVector<nccs::TSharkPacket>");
    qRegisterMetaType<nccs::PacketSummary>("nccs::PacketSummary");
    qRegisterMetaType<QVector<nccs::PacketSummary>>("QVector<nccs::PacketSummary>");

    QCommandLineParser parser;
    parser.setApplicationDescription("RTSP Protocol Analyzer");
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption urlOption(QStringList() << "u" << "url", "RTSP URL to auto-start", "url");
    parser.addOption(urlOption);

    // Phase 1 Performance Optimization Options
    parser.addOption({ "expert-batch-enabled", "Enable expert mode batching", "bool", "true" });
    parser.addOption({ "expert-batch-interval-ms", "Expert mode batch interval in ms", "ms", "80" });
    parser.addOption({ "expert-batch-max-pending", "Max pending packets before dropping", "count", "20000" });
    parser.addOption({ "expert-batch-drop-policy", "Drop policy (drop_oldest/drop_newest)", "policy", "drop_oldest" });
    parser.addOption({ "expert-model-enabled", "Enable QAbstractTableModel implementation (Phase 2)", "bool", "false" });
    parser.addOption({ "expert-anomaly-enabled", "Enable anomaly detection", "bool", "false" });
    parser.addOption({ "expert-anomaly-reorder-window", "Anomaly reorder window", "window", "0" });
    parser.addOption({ "expert-silent-enabled", "Enable silent mode when backgrounded", "bool", "true" });
    parser.addOption({ "expert-silent-flush-interval-ms", "Silent mode flush interval in ms", "ms", "1000" });

    parser.process(app);

    // Set properties for other modules to read
    auto setProperty = [&](const QString& arg, const QString& prop, QVariant::Type type, QVariant defaultValue) {
        if (parser.isSet(arg)) {
            QString val = parser.value(arg);
            if (type == QVariant::Bool) app.setProperty(prop.toUtf8().constData(), val.toLower() == "true" || val == "1");
            else if (type == QVariant::Int) app.setProperty(prop.toUtf8().constData(), val.toInt());
            else app.setProperty(prop.toUtf8().constData(), val);
        } else {
            app.setProperty(prop.toUtf8().constData(), defaultValue);
        }
    };

    setProperty("expert-batch-enabled", "expert.batch.enabled", QVariant::Bool, true);
    setProperty("expert-batch-interval-ms", "expert.batch.interval_ms", QVariant::Int, 80);
    setProperty("expert-batch-max-pending", "expert.batch.max_pending_packets", QVariant::Int, 20000);
    setProperty("expert-batch-drop-policy", "expert.batch.drop_policy", QVariant::String, "drop_oldest");
    setProperty("expert-model-enabled", "expert.model.enabled", QVariant::Bool, false);
    setProperty("expert-anomaly-enabled", "expert.anomaly.enabled", QVariant::Bool, false);
    setProperty("expert-anomaly-reorder-window", "expert.anomaly.reorder_window", QVariant::Int, 0);
    setProperty("expert-silent-enabled", "expert.silent.enabled", QVariant::Bool, true);
    setProperty("expert-silent-flush-interval-ms", "expert.silent.flush_interval_ms", QVariant::Int, 1000);

    // Enable qDebug output to console
    QLoggingCategory::setFilterRules("*.debug=true;qt.*.debug=false");

    // Set application information
    QApplication::setApplicationName("RTSP Analyzer");
    QApplication::setApplicationVersion("1.0.0");
    QApplication::setOrganizationName("NCCS");

    // Apply Fluent x Apple hybrid theme (Fusion style + global QSS + token font).
    nccs::theme::applyGlobal(&app);

    // Reapply global theme when mode changes
    QObject::connect(&ThemeManager::instance(), &ThemeManager::modeChanged, &app, [&app](ThemeManager::Mode) {
        nccs::theme::applyGlobal(&app);
    });

    // Create and show main window
    RTSPAnalysisPage analysisPage;
    analysisPage.setWindowTitle("RTSP Protocol Analyzer");
    analysisPage.resize(1800, 1100);
    analysisPage.setWindowFlag(Qt::Window, true);
    analysisPage.show();

    // Win11 Mica backdrop must be applied after the HWND is realized (post show()).
    nccs::theme::applyWindowChrome(&analysisPage, /*dark=*/false);

    analysisPage.showNormal();
    analysisPage.raise();
    analysisPage.activateWindow();

    QTimer::singleShot(0, [&analysisPage]() {
        QScreen* screen = analysisPage.screen();
        if (!screen) {
            screen = QGuiApplication::primaryScreen();
        }
        if (screen) {
            const QRect avail = screen->availableGeometry();
            QRect g = analysisPage.frameGeometry();
            if (!avail.intersects(g)) {
                const int w = qMin(g.width(), avail.width() - 40);
                const int h = qMin(g.height(), avail.height() - 40);
                analysisPage.resize(qMax(900, w), qMax(640, h));
                const QPoint center = avail.center() - QPoint(analysisPage.width() / 2, analysisPage.height() / 2);
                analysisPage.move(center);
            }
        }
        analysisPage.showNormal();
        analysisPage.raise();
        analysisPage.activateWindow();
        analysisPage.setWindowFlag(Qt::WindowStaysOnTopHint, true);
        analysisPage.show();
        analysisPage.raise();
        analysisPage.activateWindow();
        QTimer::singleShot(300, [&analysisPage]() {
            analysisPage.setWindowFlag(Qt::WindowStaysOnTopHint, false);
            analysisPage.show();
            analysisPage.raise();
            analysisPage.activateWindow();
        });
        qDebug() << "[Main] Window visible:" << analysisPage.isVisible()
                 << "winId:" << analysisPage.winId()
                 << "geometry:" << analysisPage.frameGeometry();
    });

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
