#ifndef RTSP_SESSION_CONTEXT_H
#define RTSP_SESSION_CONTEXT_H

#include <QString>
#include <QDateTime>
#include <atomic>

namespace nccs {

/**
 * @brief RTSP Session Context
 * Centralized state management for an active analysis session.
 * Shared between Controller and UI components.
 */
struct RTSPSessionContext {
    // Session Identity
    QString url;
    QString deviceName;
    QDateTime startTime;
    
    // Connection State
    uint16_t rtpPort = 0;
    QString transportType; // "TCP" or "UDP"
    bool isAnalyzing = false;
    
    // Performance Markers
    int targetBatchIntervalMs = 200;
    
    // Thread-safe flags
    std::atomic<bool> isConnected{false};
    std::atomic<bool> hasVideoData{false};

    void reset() {
        url.clear();
        deviceName.clear();
        startTime = QDateTime();
        rtpPort = 0;
        transportType.clear();
        isAnalyzing = false;
        isConnected = false;
        hasVideoData = false;
    }
};

} // namespace nccs

#endif // RTSP_SESSION_CONTEXT_H
