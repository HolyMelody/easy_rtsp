#pragma once

#include <QObject>
#include <QMap>
#include <QString>
#include <QMutex>
#include <memory>
#include "analysis/StreamDiagnosticSession.h"

namespace nccs {

/**
 * @brief AnalysisSessionManager is the central Data Hub (Phase 4).
 * Manages the lifecycle of StreamDiagnosticSessions and routes data from providers.
 */
class AnalysisSessionManager : public QObject {
    Q_OBJECT

public:
    static AnalysisSessionManager& instance();

    // Session Management
    StreamDiagnosticSession* createSession(const QString& url);
    StreamDiagnosticSession* getSession(const QString& url);
    void removeSession(const QString& url);
    void clearAll();

private:
    explicit AnalysisSessionManager(QObject* parent = nullptr);
    ~AnalysisSessionManager() = default;

    AnalysisSessionManager(const AnalysisSessionManager&) = delete;
    AnalysisSessionManager& operator=(const AnalysisSessionManager&) = delete;

    QMap<QString, StreamDiagnosticSession*> m_sessions;
    mutable QMutex m_mutex;
};

} // namespace nccs
