#include "ThemeManager.h"

namespace nccs {

namespace {
constexpr const char* kOrganization = "NCCS";
constexpr const char* kApplication  = "RTSPAnalyzer";
constexpr const char* kModeKey      = "theme/mode";
constexpr const char* kLightValue   = "light";
constexpr const char* kDarkValue    = "dark";
} // namespace

ThemeManager& ThemeManager::instance() {
    static ThemeManager instance;
    return instance;
}

ThemeManager::ThemeManager(QObject* parent)
    : QObject(parent) {
    loadFromSettings();
}

ThemeManager::Mode ThemeManager::mode() const {
    return m_mode;
}

bool ThemeManager::isDarkSupported() const {
    // PR-2: return true once dark QSS lands
    return false;
}

void ThemeManager::toggle() {
    setMode(mode() == Mode::Light ? Mode::Dark : Mode::Light);
}

void ThemeManager::setMode(Mode mode) {
    if (mode == Mode::Dark && !isDarkSupported()) {
        emit unsupportedModeRequested(mode);
        return;
    }

    if (mode == m_mode) {
        return;
    }

    m_mode = mode;
    saveToSettings();
    emit modeChanged(m_mode);
}

void ThemeManager::loadFromSettings() {
    QSettings settings(kOrganization, kApplication);
    const QString value = settings.value(kModeKey, QString(kLightValue)).toString();
    if (value.compare(kDarkValue, Qt::CaseInsensitive) == 0) {
        m_mode = Mode::Dark;
    } else {
        m_mode = Mode::Light;
    }
}

void ThemeManager::saveToSettings() const {
    QSettings settings(kOrganization, kApplication);
    settings.setValue(kModeKey,
                      QString::fromLatin1(m_mode == Mode::Dark ? kDarkValue : kLightValue));
}

} // namespace nccs
