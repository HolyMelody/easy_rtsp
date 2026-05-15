#include "AnalysisSessionManager.h"

namespace nccs {

AnalysisSessionManager& AnalysisSessionManager::instance() {
    static AnalysisSessionManager inst;
    return inst;
}

AnalysisSessionManager::AnalysisSessionManager(QObject* parent)
    : QObject(parent)
{
}

StreamDiagnosticSession* AnalysisSessionManager::createSession(const QString& url) {
    QMutexLocker locker(&m_mutex);
    if (m_sessions.contains(url)) {
        return m_sessions[url];
    }

    auto session = new StreamDiagnosticSession(url, this);
    m_sessions[url] = session;
    return session;
}

StreamDiagnosticSession* AnalysisSessionManager::getSession(const QString& url) {
    QMutexLocker locker(&m_mutex);
    return m_sessions.value(url, nullptr);
}

void AnalysisSessionManager::removeSession(const QString& url) {
    QMutexLocker locker(&m_mutex);
    auto session = m_sessions.take(url);
    if (session) {
        session->deleteLater();
    }
}

void AnalysisSessionManager::clearAll() {
    QMutexLocker locker(&m_mutex);
    for (auto session : m_sessions) {
        session->deleteLater();
    }
    m_sessions.clear();
}

} // namespace nccs
