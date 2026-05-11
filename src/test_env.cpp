#include "EnvironmentChecker.h"
#include <QDebug>
#include <QCoreApplication>
#include <iostream>

using namespace nccs;

int main(int argc, char *argv[]) {
    QCoreApplication a(argc, argv);
    
    std::cout << "Starting Environment Check..." << std::endl;
    
    EnvironmentStatus status = EnvironmentChecker::checkAll();
    
    std::cout << "--- TShark ---" << std::endl;
    std::cout << "Available: " << (status.tsharkAvailable ? "YES" : "NO") << std::endl;
    if (status.tsharkAvailable) {
        std::cout << "Path: " << status.tsharkPath.toStdString() << std::endl;
        std::cout << "Version: " << status.tsharkVersion.toStdString() << std::endl;
    }
    
    std::cout << "--- Npcap ---" << std::endl;
    std::cout << "Available: " << (status.npcapAvailable ? "YES" : "NO") << std::endl;
    if (status.npcapAvailable) {
        std::cout << "Version: " << status.npcapVersion.toStdString() << std::endl;
    }
    
    std::cout << "--- FFmpeg ---" << std::endl;
    std::cout << "Available: " << (status.ffmpegAvailable ? "YES" : "NO") << std::endl;
    
    return 0;
}
