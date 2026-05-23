#include "AiToolCardWidget.h"
#include "AiAnalysisPalette.h"

#include <QPainter>
#include <QPainterPath>
#include <QFont>
#include <QFontMetrics>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QVariantMap>
#include <algorithm>

// Mirrors the look-and-feel of AiChatDelegate::paintToolCallCard. Kept
// independent so the chat delegate stays focused on chat rows; if the two
// diverge in the future they can do so without dragging each other along.

namespace nccs {

namespace {

constexpr int kOuterMarginV = 6;
constexpr int kOuterMarginH = 8;
constexpr int kCardPad = 10;
constexpr int kAccentW = 3;

QFont bodyFont()
{
    QFont f;
    f.setPixelSize(13);
    return f;
}

QFont monoFont(int pixelSize, bool bold = false)
{
    QFont f("Consolas");
    f.setStyleHint(QFont::Monospace);
    f.setPixelSize(pixelSize);
    f.setBold(bold);
    return f;
}

int wrappedTextHeight(const QString& text, const QFont& font, int width)
{
    if (text.isEmpty() || width <= 0) return 0;
    QFontMetrics fm(font);
    const QRect r = fm.boundingRect(QRect(0, 0, width, 1 << 20),
                                    Qt::TextWordWrap | Qt::TextWrapAnywhere,
                                    text);
    return r.height();
}

QString compactJson(const QVariantMap& m)
{
    const QJsonDocument doc(QJsonObject::fromVariantMap(m));
    return QString::fromUtf8(doc.toJson(QJsonDocument::Compact));
}

QString truncateForDisplay(const QString& s, int maxChars = 300)
{
    if (s.size() <= maxChars) return s;
    return s.left(maxChars) + QStringLiteral("…");
}

struct StatusStyle { QColor fg; QColor bg; };
StatusStyle toolStatusStyle(const QString& s, const AiAnalysisPalette& pal)
{
    if (s.compare("ok", Qt::CaseInsensitive) == 0
        || s.compare("success", Qt::CaseInsensitive) == 0) {
        return { pal.statusOkFg, pal.statusOkBg };
    }
    if (s.compare("error", Qt::CaseInsensitive) == 0
        || s.compare("failed", Qt::CaseInsensitive) == 0) {
        return { pal.statusErrFg, pal.statusErrBg };
    }
    return { pal.statusPendFg, pal.statusPendBg };
}

int measureCard(const QVariantMap& metadata, int innerWidth)
{
    int h = 0;
    const int cardInner = std::max(0, innerWidth - 2 * kCardPad - kAccentW);

    // Header row
    h += kCardPad;
    h += 20;
    h += 8;

    // Arguments label + JSON block
    const QVariantMap args = metadata.value(QStringLiteral("arguments")).toMap();
    const QString argsJson = compactJson(args);
    QFont labelF = bodyFont(); labelF.setPixelSize(11); labelF.setBold(true);
    QFont monoF = monoFont(11);
    h += QFontMetrics(labelF).height();
    h += 4;
    const int jsonInner = std::max(1, cardInner - 12);
    const int argsH = wrappedTextHeight(argsJson, monoF, jsonInner);
    h += argsH + 12;

    // Result preview if present
    const QString result = metadata.value(QStringLiteral("result_preview")).toString();
    if (!result.isEmpty()) {
        h += 8;
        h += QFontMetrics(labelF).height();
        h += 4;
        const QString shown = truncateForDisplay(result, 300);
        const int resH = wrappedTextHeight(shown, monoF, jsonInner);
        h += resH + 12;
    }
    h += kCardPad;
    return h;
}

} // namespace

AiToolCardWidget::AiToolCardWidget(const QVariantMap& metadata, QWidget* parent)
    : QWidget(parent), m_metadata(metadata)
{
    setAttribute(Qt::WA_TranslucentBackground, false);
    setAutoFillBackground(false);
}

int AiToolCardWidget::heightForWidth(const QVariantMap& metadata, int outerWidth)
{
    const int innerW = std::max(0, outerWidth - 2 * kOuterMarginH);
    return measureCard(metadata, innerW) + 2 * kOuterMarginV;
}

void AiToolCardWidget::onThemeChanged()
{
    update();
}

void AiToolCardWidget::recomputeHeight()
{
    const int innerW = std::max(0, m_cachedWidth - 2 * kOuterMarginH);
    m_cachedHeight = measureCard(m_metadata, innerW) + 2 * kOuterMarginV;
    updateGeometry();
}

QSize AiToolCardWidget::sizeHint() const
{
    // Width is driven by the parent list view; pick a sensible default for
    // initial layout, then resizeEvent will fix it.
    const int w = m_cachedWidth > 0 ? m_cachedWidth : 280;
    const int h = m_cachedHeight > 0 ? m_cachedHeight : 90;
    return QSize(w, h);
}

void AiToolCardWidget::resizeEvent(QResizeEvent* event)
{
    if (event->size().width() != m_cachedWidth) {
        m_cachedWidth = event->size().width();
        recomputeHeight();
    }
    QWidget::resizeEvent(event);
}

void AiToolCardWidget::paintEvent(QPaintEvent*)
{
    const auto& pal = aiAnalysisPalette();
    QPainter p(this);
    p.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);

    const int w = width() - 2 * kOuterMarginH;
    if (w <= 0) return;
    const int x = kOuterMarginH;
    int y = kOuterMarginV;
    const int totalH = std::max(0, height() - 2 * kOuterMarginV);

    const QRect cardR(x, y, w, totalH);

    // Card background + border
    p.setPen(QPen(pal.toolCardBorder, 1));
    p.setBrush(pal.toolCardFill);
    p.drawRoundedRect(cardR, 10, 10);

    // Left accent strip clipped to the rounded card.
    {
        QPainterPath clip;
        clip.addRoundedRect(QRectF(cardR), 10, 10);
        p.save();
        p.setClipPath(clip);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.toolAccent);
        p.drawRect(QRect(x, y, kAccentW, totalH));
        p.restore();
    }

    const int innerLeft  = x + kCardPad + kAccentW;
    const int innerRight = x + w - kCardPad;
    const int innerW     = std::max(0, innerRight - innerLeft);
    int cy = y + kCardPad;

    // Header: icon + tool name + status pill
    {
        const QString toolName = m_metadata.value(QStringLiteral("tool_name")).toString();
        const QString status   = m_metadata.value(QStringLiteral("status")).toString();
        const double latencyMs = m_metadata.value(QStringLiteral("latency_ms")).toDouble();

        QFont iconF = monoFont(12, true);
        p.setFont(iconF);
        p.setPen(pal.toolName);
        QFontMetrics ifm(iconF);
        const QString icon = QStringLiteral("[tool]");
        const int iconW = ifm.horizontalAdvance(icon);
        const int headerBaseY = cy + ifm.ascent() + (20 - ifm.height()) / 2;
        p.drawText(innerLeft, headerBaseY, icon);

        const int nameX = innerLeft + iconW + 6;
        const QString displayName = toolName.isEmpty()
            ? QStringLiteral("(unnamed)") : toolName;
        p.drawText(nameX, headerBaseY, displayName);
        const int nameW = ifm.horizontalAdvance(displayName);

        const StatusStyle ss = toolStatusStyle(status, pal);
        const QString statusText = status.isEmpty()
            ? QStringLiteral("pending") : status;
        QFont pillF = bodyFont(); pillF.setPixelSize(11); pillF.setBold(true);
        QFontMetrics pfm(pillF);
        const int pillH = pfm.height() + 4;
        const int pillW = pfm.horizontalAdvance(statusText) + 14;
        const int pillX = innerRight - pillW;
        const int pillY = cy + (20 - pillH) / 2;
        const QRect pillR(pillX, pillY, pillW, pillH);
        p.setPen(Qt::NoPen);
        p.setBrush(ss.bg);
        p.drawRoundedRect(pillR, pillH / 2.0, pillH / 2.0);
        p.setFont(pillF);
        p.setPen(ss.fg);
        p.drawText(pillR, Qt::AlignCenter, statusText);

        if (latencyMs > 0.0) {
            QFont lf = bodyFont(); lf.setPixelSize(11);
            p.setFont(lf);
            p.setPen(pal.timestamp);
            const QString lat = QStringLiteral(" · %1s")
                .arg(latencyMs / 1000.0, 0, 'f', 1);
            QFontMetrics lfm(lf);
            const int latX = nameX + nameW;
            const int latRight = latX + lfm.horizontalAdvance(lat);
            if (latRight + 8 < pillX) {
                p.drawText(latX, headerBaseY, lat);
            }
        }
        cy += 20 + 8;
    }

    // Arguments
    {
        QFont labelF = bodyFont(); labelF.setPixelSize(11); labelF.setBold(true);
        QFontMetrics lfm(labelF);
        p.setFont(labelF);
        p.setPen(pal.muted);
        p.drawText(innerLeft, cy + lfm.ascent(), QStringLiteral("Arguments:"));
        cy += lfm.height() + 4;

        const QString argsJson = compactJson(
            m_metadata.value(QStringLiteral("arguments")).toMap());
        QFont monoF = monoFont(11);
        const int jsonInner = std::max(1, innerW - 12);
        const int argsH = wrappedTextHeight(argsJson, monoF, jsonInner);
        const QRect jsonR(innerLeft, cy, innerW, argsH + 12);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.jsonFill);
        p.drawRoundedRect(jsonR, 8, 8);
        p.setFont(monoF);
        p.setPen(pal.jsonText);
        p.drawText(QRect(innerLeft + 6, cy + 6, jsonInner, argsH),
                   Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, argsJson);
        cy += argsH + 12;
    }

    // Result preview
    const QString result = m_metadata.value(QStringLiteral("result_preview")).toString();
    if (!result.isEmpty()) {
        cy += 8;
        QFont labelF = bodyFont(); labelF.setPixelSize(11); labelF.setBold(true);
        QFontMetrics lfm(labelF);
        p.setFont(labelF);
        p.setPen(pal.muted);
        p.drawText(innerLeft, cy + lfm.ascent(), QStringLiteral("Result:"));
        cy += lfm.height() + 4;

        const QString shown = truncateForDisplay(result, 300);
        QFont monoF = monoFont(11);
        const int jsonInner = std::max(1, innerW - 12);
        const int resH = wrappedTextHeight(shown, monoF, jsonInner);
        const QRect resR(innerLeft, cy, innerW, resH + 12);
        p.setPen(Qt::NoPen);
        p.setBrush(pal.jsonFill);
        p.drawRoundedRect(resR, 8, 8);
        p.setFont(monoF);
        p.setPen(pal.jsonText);
        p.drawText(QRect(innerLeft + 6, cy + 6, jsonInner, resH),
                   Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, shown);
    }
}

} // namespace nccs
