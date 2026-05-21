#pragma once

class QWidget;

namespace nccs::theme {

// Apply Win11 Mica backdrop to a top-level window.
// - On Win11 (build >= 22621): enables Mica via DWMWA_SYSTEMBACKDROP_TYPE.
// - On older Win10 / Win11 22000: falls back to legacy DWMWA_MICA_EFFECT.
// - On unsupported platforms: no-op, returns false.
//
// Returns true if a backdrop was applied.
bool applyMicaBackdrop(QWidget* window, bool dark = false);

// Set window dark/light mode for the non-client area (title bar).
bool setWindowDarkMode(QWidget* window, bool dark);

} // namespace nccs::theme
