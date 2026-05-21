#pragma once

#include <QString>

class QApplication;
class QLabel;
class QWidget;

namespace nccs::theme {

// ─── Global setup ────────────────────────────────────────────────────────────
// Applied once at startup. Installs Fusion style, default font, and a global
// QSS that styles every QWidget subclass (buttons, inputs, scrollbars, etc.).
void applyGlobal(QApplication* app);

// Apply Win11 Mica backdrop + dark/light non-client area to a top-level window.
// Safe to call on Win10 (no-op) and after the window has been shown.
void applyWindowChrome(QWidget* window, bool dark = false);

// ─── Component-level QSS getters (new, token-driven API) ─────────────────────
QString cardStyle();             // surface card with subtle stroke
QString elevatedCardStyle();     // floating panel with stronger stroke
QString primaryButtonStyle();    // Fluent solid accent
QString secondaryButtonStyle();  // Apple-style ghost / outline
QString ghostButtonStyle();      // transparent hover-only
QString destructiveButtonStyle();
QString inputStyle();
QString tabBarStyle();
QString tableStyle();
QString treeStyle();
QString toolbarStyle();
QString filterBarStyle();
QString toggleButtonStyle();
QString statusPillStyle(const QString& tone = QStringLiteral("info"));
QString scrollBarStyle();

// AI analysis page composite QSS (kept as a single block — page-specific theme).
QString aiAnalysisPageStyle();

// Inline label helpers (legacy API, still used in many places).
QString metricLabelStyle(const QString& colorHex);
QString refreshLabelIdleStyle();
QString refreshLabelWarningStyle();
QString refreshLabelActiveStyle();
QString environmentOkStyle();
QString environmentBadStyle();

void applyMetricLabelStyle(QLabel* label, const QString& colorHex,
                           const QString& extra = QString());

// ─── Legacy aliases (kept so existing call sites compile unchanged) ──────────
QString deepToolbarStyle();
QString deepFilterBarStyle();
QString deepToggleButtonStyle();
QString deepExportButtonStyle();
QString deepProtocolTreeStyle();
QString modernTabWidgetStyle();
QString modernTableStyle();
QString modernCardStyle();
QString metricPillStyle();

} // namespace nccs::theme
