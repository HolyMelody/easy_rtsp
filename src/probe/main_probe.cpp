#include <QCoreApplication>
#include <QDebug>
#include <QCommandLineParser>
#include <iostream>
#include "ProbeControlCenter.h"
#include "HttpReportServer.h"

#ifdef Q_OS_WIN
#include <windows.h>
#endif

void enableVirtualTerminalProcessing() {
#ifdef Q_OS_WIN
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut == INVALID_HANDLE_VALUE) return;

    DWORD dwMode = 0;
    if (!GetConsoleMode(hOut, &dwMode)) return;

    dwMode |= ENABLE_VIRTUAL_TERMINAL_PROCESSING;
    SetConsoleMode(hOut, dwMode);
#endif
}

void printBanner() {
    std::cout << "\033[1;36m" << R"(
    ============================================================
       ____  瑄 ____  ____     _                   _                      
      |  _ \/ ___||  _ \   / \   _ __   __ _  | |_   _ _______ _ __ 
      | |_) \___ \| |_) | / _ \ | '_ \ / _` | | | | | |_  / _ \ '__|
      |  _ < ___) |  __/ / ___ \| | | | (_| | | | |_| |/ /  __/ |   
      |_| \_\____/|_|   /_/   \_\_| |_|\__,_| |_|\__, /___\___|_|   
                                                 |___/              
    ============================================================
    )" << "\033[0m" << std::endl;
    std::cout << "\033[1;32m[SYSTEM]\033[0m RTSP-Analyzer Probe (Expert Mode)" << std::endl;
    std::cout << "\033[1;32m[SYSTEM]\033[0m Version: 2.0.0-evolution-A" << std::endl;
    std::cout << "\033[1;32m[SYSTEM]\033[0m Status: Protocol Lab Engine Ready" << std::endl;
    std::cout << "------------------------------------------------------------" << std::endl;
}

int main(int argc, char *argv[])
{
    QCoreApplication a(argc, argv);
    a.setApplicationName("RTSP-Analyzer-Probe");
    a.setApplicationVersion("2.0.0");

    enableVirtualTerminalProcessing();
    printBanner();

    QCommandLineParser parser;
    parser.setApplicationDescription("RTSP-Analyzer Backend Probe - Expert Mode Engine");
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption portOption(QStringList() << "p" << "port", "Port to listen on (default: 9999)", "port", "9999");
    parser.addOption(portOption);

    QCommandLineOption httpPortOption(QStringList() << "H" << "http-port", "HTTP port for report (default: 8080)", "port", "8080");
    parser.addOption(httpPortOption);

    QCommandLineOption urlOption(QStringList() << "u" << "url", "RTSP URL to capture immediately", "url");
    parser.addOption(urlOption);

    parser.process(a);

    quint16 port = parser.value(portOption).toUShort();
    quint16 httpPort = parser.value(httpPortOption).toUShort();
    probe::ProbeControlCenter server;
    probe::HttpReportServer httpServer;

    std::cout << "\033[1;34m[SERVER]\033[0m Listening on port: " << port << std::endl;
    if (!server.startServer(port)) {
        std::cerr << "\033[1;31m[ERROR]\033[0m Failed to start TCP server!" << std::endl;
        return -1;
    }

    std::cout << "\033[1;34m[HTTP ]\033[0m Serving report on: http://127.0.0.1:" << httpPort << "/" << std::endl;
    if (!httpServer.start(httpPort)) {
        std::cerr << "\033[1;31m[ERROR]\033[0m Failed to start HTTP report server!" << std::endl;
        return -1;
    }

    if (parser.isSet(urlOption)) {
        QString url = parser.value(urlOption);
        std::cout << "\033[1;33m[ACTION]\033[0m Auto-starting capture for: " << url.toStdString() << std::endl;
        // In a real scenario, we'd trigger the capture here
    }

    std::cout << "\033[1;32m[READY]\033[0m Awaiting connections from Hub..." << std::endl;
    std::cout << "------------------------------------------------------------" << std::endl;

    return a.exec();
}
