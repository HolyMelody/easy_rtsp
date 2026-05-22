#pragma once

#include <QObject>
#include <QSettings>
#include <QString>

namespace nccs {

class ThemeManager : public QObject {
    Q_OBJECT
public:
    enum class Mode {
        Light,
        Dark
    };
    Q_ENUM(Mode)

    static ThemeManager& instance();

    Mode mode() const;
    bool isDarkSupported() const;   // PR-1 returns false; PR-2 will return true

    // Toggle convenience: flip Light <-> Dark
    void toggle();

    // Explicit setter
    void setMode(Mode mode);

signals:
    // Emitted whenever mode() changes. UI consumers listen and re-apply QSS.
    void modeChanged(Mode newMode);

    // Emitted when user tries to switch to a mode that isn't supported yet
    // (PR-1: triggered when setMode(Dark) is called). UI consumer should show
    // a non-blocking toast / status message.
    void unsupportedModeRequested(Mode requested);

private:
    explicit ThemeManager(QObject* parent = nullptr);
    void loadFromSettings();
    void saveToSettings() const;

    Mode m_mode = Mode::Light;
};

} // namespace nccs
