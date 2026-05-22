#include "AiChatDelegate.h"
#include "AiChatModel.h"

#include <QPainter>
#include <QPainterPath>
#include <QTextDocument>
#include <QAbstractTextDocumentLayout>
#include <QFontMetrics>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStyleOptionViewItem>
#include <QModelIndex>
#include <QPalette>
#include <QVariantList>
#include <algorithm>
#include <cmath>
#include <memory>

namespace nccs {

namespace {

// ----- Colour palette (PR-1 hard-coded; PR-2 to migrate to UiTheme) ---------
constexpr const char* kColUserFill      = "#DBEAFE";
constexpr const char* kColUserBorder    = "#93C5FD";
constexpr const char* kColAiFill        = "#FFFFFF";
constexpr const char* kColAiBorder      = "#CBD5E1";
constexpr const char* kColSysFill       = "#FFFBEB";
constexpr const char* kColSysBorder     = "#FCD34D";

constexpr const char* kColUserBadge     = "#1D4ED8";
constexpr const char* kColAiBadge       = "#334155";
constexpr const char* kColSysBadge      = "#9A3412";
constexpr const char* kColTimestamp     = "#94A3B8";

constexpr const char* kColBodyDefault   = "#0F172A";
constexpr const char* kColBodySystem    = "#78350F";
constexpr const char* kColDivider       = "#E2E8F0";
constexpr const char* kColMuted         = "#64748B";

// Diagnosis card
constexpr const char* kColKickerBlue    = "#2563EB";
constexpr const char* kColConfFill      = "#F8FBFF";
constexpr const char* kColConfBorder    = "#BFDBFE";
constexpr const char* kColConfTitle     = "#1D4ED8";
constexpr const char* kColConfBody      = "#475569";
constexpr const char* kColSourceFill    = "#FFFFFF";
constexpr const char* kColSourceBorder  = "#E2E8F0";
constexpr const char* kColSourceTitle   = "#0F172A";
constexpr const char* kColSourceSub     = "#64748B";

// Tool call card
constexpr const char* kColToolCardFill  = "#F8FAFC";
constexpr const char* kColToolCardBord  = "#E2E8F0";
constexpr const char* kColToolAccent    = "#2563EB";
constexpr const char* kColToolName      = "#0F172A";
constexpr const char* kColJsonFill      = "#F1F5F9";
constexpr const char* kColJsonText      = "#243447";

struct StatusStyle { QColor fg; QColor bg; };
StatusStyle toolStatusStyle(const QString& s)
{
    if (s.compare("ok", Qt::CaseInsensitive) == 0
        || s.compare("success", Qt::CaseInsensitive) == 0) {
        return { QColor("#10B981"), QColor("#ECFDF5") };
    }
    if (s.compare("error", Qt::CaseInsensitive) == 0
        || s.compare("failed", Qt::CaseInsensitive) == 0) {
        return { QColor("#EF4444"), QColor("#FEF2F2") };
    }
    // Default: pending
    return { QColor("#F59E0B"), QColor("#FFFBEB") };
}

QFont badgeFont()
{
    QFont f;
    f.setPixelSize(10);
    f.setBold(true);
    return f;
}

QFont bodyFont()
{
    QFont f;
    f.setPixelSize(13);
    return f;
}

QFont kickerFont()
{
    QFont f;
    f.setPixelSize(11);
    f.setBold(true);
    f.setLetterSpacing(QFont::AbsoluteSpacing, 0.5);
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

// Build a configured QTextDocument used both for measurement and paint.
// Markdown for assistant, plain text for everyone else.
std::unique_ptr<QTextDocument> makeBodyDoc(const QString& role,
                                           const QString& content,
                                           int innerWidth)
{
    auto doc = std::make_unique<QTextDocument>();
    doc->setDocumentMargin(0);
    doc->setDefaultFont(bodyFont());

    const QString bodyColor = (role == "system")
        ? QString::fromLatin1(kColBodySystem)
        : QString::fromLatin1(kColBodyDefault);
    doc->setDefaultStyleSheet(
        QStringLiteral("body{color:%1; font-size:13px; line-height:1.5;}")
            .arg(bodyColor));

    if (role == "assistant") {
        doc->setMarkdown(content);
    } else {
        doc->setPlainText(content);
    }
    doc->setTextWidth(innerWidth);
    return doc;
}

// Wrap-aware height for a single mono/sans block in a given width.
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

} // namespace

// ============================================================================
//  Construction
// ============================================================================
AiChatDelegate::AiChatDelegate(QObject* parent)
    : QStyledItemDelegate(parent)
{
}

void AiChatDelegate::invalidateCache()
{
    m_heightCache.clear();
    m_docCache.clear();
}

// Cache of pre-built+laid-out QTextDocuments per (row, width).
// Avoids the markdown-parse + text-layout cost on every paint/sizeHint call,
// which was the main cause of scroll jank.
std::shared_ptr<QTextDocument> AiChatDelegate::bodyDoc(
    const QModelIndex& idx, const QString& role, const QString& content,
    int innerWidth) const
{
    const CacheKey key(QPersistentModelIndex(idx), innerWidth);
    auto it = m_docCache.find(key);
    if (it != m_docCache.end()) {
        return it.value();
    }
    auto doc = makeBodyDoc(role, content, innerWidth);
    std::shared_ptr<QTextDocument> shared(doc.release());
    // Soft cap to avoid unbounded memory growth on long sessions.
    if (m_docCache.size() > 64) {
        m_docCache.clear();
    }
    m_docCache.insert(key, shared);
    return shared;
}

// ============================================================================
//  Layout
// ============================================================================
AiChatDelegate::RowLayout AiChatDelegate::computeLayout(
    const QStyleOptionViewItem& opt, const QModelIndex& idx) const
{
    RowLayout L;
    L.role       = idx.data(AiChatModel::RoleType).toString();
    L.content    = idx.data(AiChatModel::RoleContent).toString();
    L.timestamp  = idx.data(AiChatModel::RoleTimestamp).toString();
    L.metadata   = idx.data(AiChatModel::RoleMetadata).toMap();
    L.isThinking = idx.data(AiChatModel::RoleIsThinking).toBool();

    L.availableWidth = std::max(0, opt.rect.width() - 2 * kOuterMarginH);

    double ratio = kAiMaxW;
    if (L.role == QLatin1String("user")) {
        ratio = kUserMaxW;
    } else if (L.role == QLatin1String("system")) {
        ratio = kSysMaxW;
    }
    L.bubbleMaxWidth   = int(L.availableWidth * ratio);
    L.bubbleInnerWidth = std::max(0, L.bubbleMaxWidth - 2 * kBubblePadding);

    L.badgeHeight = QFontMetrics(badgeFont()).height();

    if (L.isThinking) {
        L.bodyHeight = QFontMetrics(bodyFont()).height() + 4;
    } else {
        auto doc = bodyDoc(idx, L.role, L.content, L.bubbleInnerWidth);
        L.bodyHeight = int(doc->size().height());
    }

    L.metaHeight = measureMetadataHeight(L.metadata, L.bubbleInnerWidth);

    L.bubbleHeight = L.bodyHeight
                   + (L.metaHeight > 0
                          ? kMetaGap + kDividerHeight + L.metaHeight
                          : 0)
                   + 2 * kBubblePadding;

    L.totalHeight = kOuterMarginV + L.badgeHeight + kBadgeGap
                  + L.bubbleHeight + kOuterMarginV;
    return L;
}

int AiChatDelegate::measureMetadataHeight(const QVariantMap& metadata,
                                          int innerWidth) const
{
    const QString cardType = metadata.value(QStringLiteral("card_type")).toString();
    if (cardType == QLatin1String("diagnosis_result")) {
        return measureDiagnosisCard(metadata, innerWidth);
    }
    if (cardType == QLatin1String("tool_call")) {
        return measureToolCallCard(metadata, innerWidth);
    }
    return 0;
}

int AiChatDelegate::measureDiagnosisCard(const QVariantMap& metadata,
                                         int innerWidth) const
{
    int h = 0;
    const int kKickerH = 14;
    const int kInnerCardPad = 24; // 12px each side

    // "CONFIDENCE" kicker
    h += kKickerH + 4;

    // Confidence card body: label (16px) + note wrapped
    {
        const QString note = metadata.value(QStringLiteral("confidence_note")).toString();
        const int noteW = std::max(0, innerWidth - kInnerCardPad);
        QFont nf = bodyFont();
        nf.setPixelSize(12);
        const int noteH = wrappedTextHeight(note, nf, noteW);
        QFont lf = bodyFont(); lf.setBold(true);
        const int labelH = QFontMetrics(lf).height();
        h += 10 + labelH + 4 + noteH + 10; // padding + label + gap + note + padding
    }

    // Optional status line below confidence card
    const QString status = metadata.value(QStringLiteral("status")).toString();
    if (!status.isEmpty()) {
        QFont sf = bodyFont();
        sf.setPixelSize(12);
        h += 8 + wrappedTextHeight(status, sf, innerWidth);
    }

    // "SOURCES" kicker
    h += 12 + kKickerH + 4;

    // Source cards (each ~52px) or empty notice
    const QVariantList sources = metadata.value(QStringLiteral("sources")).toList();
    if (sources.isEmpty()) {
        h += QFontMetrics(bodyFont()).height();
    } else {
        const int maxSources = std::min<int>(kMaxSourcesShown, sources.size());
        QFont titleF = bodyFont(); titleF.setBold(true);
        QFont subF   = bodyFont(); subF.setPixelSize(11);
        const int srcInner = std::max(0, innerWidth - 20); // 10px padding each side
        for (int i = 0; i < maxSources; ++i) {
            const QVariantMap src = sources.at(i).toMap();
            const int titleH = wrappedTextHeight(
                src.value(QStringLiteral("title")).toString(), titleF, srcInner);
            const QString sub = QStringLiteral("%1 / %2 / %3 %4 / confidence %5")
                .arg(src.value(QStringLiteral("source_type")).toString(),
                     src.value(QStringLiteral("source_id")).toString(),
                     src.value(QStringLiteral("count")).toString(),
                     src.value(QStringLiteral("unit")).toString(),
                     src.value(QStringLiteral("confidence")).toString());
            const int subH = wrappedTextHeight(sub, subF, srcInner);
            h += 8 + titleH + 2 + subH + 8 + 6; // pad + title + gap + sub + pad + outer margin
        }
        if (sources.size() > maxSources) {
            QFont nf = bodyFont(); nf.setPixelSize(11);
            h += 4 + QFontMetrics(nf).height();
        }
    }
    return h;
}

int AiChatDelegate::measureToolCallCard(const QVariantMap& metadata,
                                        int innerWidth) const
{
    int h = 0;
    const int kCardPad = 10;
    const int kAccentW = 3;
    const int cardInner = std::max(0, innerWidth - 2 * kCardPad - kAccentW);

    // Header row (icon + tool name + status pill)
    h += kCardPad;
    h += 20; // header row fixed
    h += 8;  // gap

    // Arguments label + JSON block
    const QVariantMap args = metadata.value(QStringLiteral("arguments")).toMap();
    const QString argsJson = compactJson(args);
    QFont labelF = bodyFont(); labelF.setPixelSize(11); labelF.setBold(true);
    QFont monoF = monoFont(11);
    h += QFontMetrics(labelF).height();
    h += 4;
    const int jsonInner = std::max(0, cardInner - 12); // 6px padding each side
    const int argsH = wrappedTextHeight(argsJson, monoF,
                                        std::max(1, jsonInner));
    h += argsH + 12; // + json pill padding (6 top + 6 bottom)

    // Result preview if present
    const QString result = metadata.value(QStringLiteral("result_preview")).toString();
    if (!result.isEmpty()) {
        h += 8;
        h += QFontMetrics(labelF).height();
        h += 4;
        const QString shown = truncateForDisplay(result, 300);
        const int resH = wrappedTextHeight(shown, monoF, std::max(1, jsonInner));
        h += resH + 12;
    }
    h += kCardPad;
    return h;
}

// ============================================================================
//  sizeHint
// ============================================================================
QSize AiChatDelegate::sizeHint(const QStyleOptionViewItem& opt,
                               const QModelIndex& idx) const
{
    const int w = opt.rect.width();
    const CacheKey key(QPersistentModelIndex(idx), w);
    auto it = m_heightCache.find(key);
    if (it != m_heightCache.end()) {
        return QSize(w, it.value());
    }
    const RowLayout L = computeLayout(opt, idx);
    m_heightCache.insert(key, L.totalHeight);
    return QSize(w, L.totalHeight);
}

// ============================================================================
//  paint
// ============================================================================
void AiChatDelegate::paint(QPainter* p,
                           const QStyleOptionViewItem& opt,
                           const QModelIndex& idx) const
{
    p->save();
    p->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);

    const RowLayout L = computeLayout(opt, idx);

    // Resolve the actual rendered bubble width: cap to bubbleMaxWidth but
    // shrink to fit content where possible. For markdown/plaintext we use
    // the document's idealWidth.
    int contentWidth = L.bubbleMaxWidth;
    if (!L.isThinking) {
        auto doc = bodyDoc(idx, L.role, L.content, L.bubbleInnerWidth);
        const int ideal = int(std::ceil(doc->idealWidth())) + 2 * kBubblePadding;
        contentWidth = std::min(L.bubbleMaxWidth, std::max(60, ideal));
        // If metadata cards exist we want the full width for readability.
        if (L.metaHeight > 0) {
            contentWidth = L.bubbleMaxWidth;
        }
    }
    const int bubbleWidth = contentWidth;

    int bubbleX = opt.rect.left() + kOuterMarginH;
    if (L.role == QLatin1String("user")) {
        bubbleX = opt.rect.right() - kOuterMarginH - bubbleWidth;
    } else if (L.role == QLatin1String("system")) {
        bubbleX = opt.rect.center().x() - bubbleWidth / 2;
    }
    const int bubbleY = opt.rect.top() + kOuterMarginV
                      + L.badgeHeight + kBadgeGap;

    // ---- Badge (above the bubble) ------------------------------------------
    {
        QString badgeWord;
        QColor badgeColor;
        if (L.role == QLatin1String("user")) {
            badgeWord = QStringLiteral("YOU");
            badgeColor = QColor(kColUserBadge);
        } else if (L.role == QLatin1String("system")) {
            badgeWord = QStringLiteral("SYSTEM");
            badgeColor = QColor(kColSysBadge);
        } else {
            badgeWord = QStringLiteral("AI");
            badgeColor = QColor(kColAiBadge);
        }
        const QString ts = L.timestamp;
        const QString sep = ts.isEmpty()
            ? QString()
            : QStringLiteral(" · "); // middle dot
        const QString fullText = badgeWord + sep + ts;

        QFont bf = badgeFont();
        p->setFont(bf);
        const QFontMetrics bfm(bf);
        const int badgeW = bfm.horizontalAdvance(fullText);
        const int wordW  = bfm.horizontalAdvance(badgeWord);

        int badgeX = bubbleX + 4;
        if (L.role == QLatin1String("user")) {
            badgeX = bubbleX + bubbleWidth - badgeW - 4;
        } else if (L.role == QLatin1String("system")) {
            badgeX = bubbleX + (bubbleWidth - badgeW) / 2;
        }
        const int badgeBaseY = opt.rect.top() + kOuterMarginV + bfm.ascent();

        // Word in role colour
        p->setPen(badgeColor);
        p->drawText(badgeX, badgeBaseY, badgeWord);
        // Separator + timestamp in muted colour
        if (!ts.isEmpty()) {
            p->setPen(QColor(kColTimestamp));
            p->drawText(badgeX + wordW, badgeBaseY, sep + ts);
        }
    }

    // ---- Bubble background -------------------------------------------------
    const QRect bubbleRect(bubbleX, bubbleY, bubbleWidth, L.bubbleHeight);
    {
        QColor fill, border;
        if (L.role == QLatin1String("user")) {
            fill = QColor(kColUserFill); border = QColor(kColUserBorder);
        } else if (L.role == QLatin1String("system")) {
            fill = QColor(kColSysFill);  border = QColor(kColSysBorder);
        } else {
            fill = QColor(kColAiFill);   border = QColor(kColAiBorder);
        }
        p->setPen(QPen(border, 1));
        p->setBrush(fill);

        if (L.role == QLatin1String("system")) {
            p->drawRoundedRect(bubbleRect, 10, 10);
        } else {
            // Asymmetric corners: 14/14/4/14 user, 14/14/14/4 assistant.
            const qreal big = 14.0;
            const qreal small = 4.0;
            const qreal tl = big;
            const qreal tr = big;
            const qreal br = (L.role == QLatin1String("user")) ? small : big;
            const qreal bl = (L.role == QLatin1String("user")) ? big : small;

            QPainterPath path;
            const QRectF r(bubbleRect);
            path.moveTo(r.left() + tl, r.top());
            path.lineTo(r.right() - tr, r.top());
            path.arcTo(QRectF(r.right() - 2 * tr, r.top(), 2 * tr, 2 * tr),
                       90, -90);
            path.lineTo(r.right(), r.bottom() - br);
            path.arcTo(QRectF(r.right() - 2 * br, r.bottom() - 2 * br, 2 * br, 2 * br),
                       0, -90);
            path.lineTo(r.left() + bl, r.bottom());
            path.arcTo(QRectF(r.left(), r.bottom() - 2 * bl, 2 * bl, 2 * bl),
                       -90, -90);
            path.lineTo(r.left(), r.top() + tl);
            path.arcTo(QRectF(r.left(), r.top(), 2 * tl, 2 * tl),
                       180, -90);
            path.closeSubpath();
            p->drawPath(path);
        }
    }

    // ---- Body content ------------------------------------------------------
    const int contentLeft = bubbleX + kBubblePadding;
    const int contentTop  = bubbleY + kBubblePadding;
    const int innerW      = bubbleWidth - 2 * kBubblePadding;

    int yCursor = contentTop;

    if (L.isThinking) {
        p->setPen(QColor(kColTimestamp));
        QFont tf = bodyFont(); tf.setPixelSize(14);
        p->setFont(tf);
        const QFontMetrics tfm(tf);
        const int textY = yCursor + tfm.ascent();
        p->drawText(contentLeft, textY, QStringLiteral("• • •"));
        yCursor += tfm.height() + 4;
    } else {
        auto doc = bodyDoc(idx, L.role, L.content, innerW);
        p->save();
        p->translate(contentLeft, yCursor);
        QAbstractTextDocumentLayout::PaintContext ctx;
        QPalette pal;
        const QColor textColor = (L.role == QLatin1String("system"))
            ? QColor(kColBodySystem) : QColor(kColBodyDefault);
        pal.setColor(QPalette::Text, textColor);
        ctx.palette = pal;
        doc->documentLayout()->draw(p, ctx);
        p->restore();
        yCursor += int(doc->size().height());
    }

    // ---- Metadata cards ----------------------------------------------------
    if (L.metaHeight > 0) {
        yCursor += kMetaGap;
        // Divider line
        p->setPen(QPen(QColor(kColDivider), 1));
        p->drawLine(contentLeft, yCursor, contentLeft + innerW, yCursor);
        yCursor += kDividerHeight + 2;

        const QRect contentRect(contentLeft, yCursor, innerW,
                                L.metaHeight);
        const QString cardType =
            L.metadata.value(QStringLiteral("card_type")).toString();
        if (cardType == QLatin1String("diagnosis_result")) {
            paintDiagnosisCard(p, contentRect, L.metadata, yCursor);
        } else if (cardType == QLatin1String("tool_call")) {
            paintToolCallCard(p, contentRect, L.metadata, yCursor);
        }
    }

    p->restore();
}

// ============================================================================
//  Diagnosis card painter
// ============================================================================
void AiChatDelegate::paintDiagnosisCard(QPainter* p,
                                        QRect contentRect,
                                        const QVariantMap& metadata,
                                        int& yOut) const
{
    const int x = contentRect.left();
    const int w = contentRect.width();
    int y = contentRect.top();

    // "CONFIDENCE" kicker
    {
        QFont kf = kickerFont();
        p->setFont(kf);
        p->setPen(QColor(kColKickerBlue));
        QFontMetrics kfm(kf);
        p->drawText(x, y + kfm.ascent(), QStringLiteral("CONFIDENCE"));
        y += kfm.height() + 4;
    }

    // Confidence card
    {
        const QString label = metadata.value(QStringLiteral("confidence_label")).toString();
        const QString note  = metadata.value(QStringLiteral("confidence_note")).toString();
        QFont nf = bodyFont(); nf.setPixelSize(12);
        const int noteW = std::max(0, w - 24);
        const int noteH = wrappedTextHeight(note, nf, noteW);
        QFont lf = bodyFont(); lf.setBold(true);
        const int labelH = QFontMetrics(lf).height();
        const int cardH = 10 + labelH + 4 + noteH + 10;
        const QRect cardR(x, y, w, cardH);

        p->setPen(QPen(QColor(kColConfBorder), 1));
        p->setBrush(QColor(kColConfFill));
        p->drawRoundedRect(cardR, 12, 12);

        // label
        p->setFont(lf);
        p->setPen(QColor(kColConfTitle));
        QFontMetrics lfm(lf);
        p->drawText(x + 12, y + 10 + lfm.ascent(), label);

        // note
        p->setFont(nf);
        p->setPen(QColor(kColConfBody));
        const QRect noteR(x + 12, y + 10 + labelH + 4, noteW, noteH);
        p->drawText(noteR, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, note);

        y += cardH;
    }

    // Optional status line
    const QString status = metadata.value(QStringLiteral("status")).toString();
    if (!status.isEmpty()) {
        y += 8;
        QFont sf = bodyFont(); sf.setPixelSize(12);
        p->setFont(sf);
        p->setPen(QColor(kColMuted));
        const int sH = wrappedTextHeight(status, sf, w);
        p->drawText(QRect(x, y, w, sH),
                    Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, status);
        y += sH;
    }

    // "SOURCES" kicker
    y += 12;
    {
        QFont kf = kickerFont();
        p->setFont(kf);
        p->setPen(QColor(kColKickerBlue));
        QFontMetrics kfm(kf);
        p->drawText(x, y + kfm.ascent(), QStringLiteral("SOURCES"));
        y += kfm.height() + 4;
    }

    // Source cards
    const QVariantList sources = metadata.value(QStringLiteral("sources")).toList();
    if (sources.isEmpty()) {
        QFont nf = bodyFont();
        p->setFont(nf);
        p->setPen(QColor(kColMuted));
        p->drawText(x, y + QFontMetrics(nf).ascent(),
                    QStringLiteral("No bounded evidence source was attached."));
        y += QFontMetrics(nf).height();
    } else {
        const int maxSources = std::min<int>(kMaxSourcesShown, sources.size());
        QFont titleF = bodyFont(); titleF.setBold(true);
        QFont subF   = bodyFont(); subF.setPixelSize(11);
        QFontMetrics tfm(titleF), sfm(subF);
        const int srcInner = std::max(0, w - 20);

        for (int i = 0; i < maxSources; ++i) {
            const QVariantMap src = sources.at(i).toMap();
            const QString title = src.value(QStringLiteral("title")).toString();
            const QString sub = QStringLiteral("%1 / %2 / %3 %4 / confidence %5")
                .arg(src.value(QStringLiteral("source_type")).toString(),
                     src.value(QStringLiteral("source_id")).toString(),
                     src.value(QStringLiteral("count")).toString(),
                     src.value(QStringLiteral("unit")).toString(),
                     src.value(QStringLiteral("confidence")).toString());
            const int titleH = wrappedTextHeight(title, titleF, srcInner);
            const int subH   = wrappedTextHeight(sub, subF, srcInner);
            const int cardH = 8 + titleH + 2 + subH + 8;

            const QRect cardR(x, y, w, cardH);
            p->setPen(QPen(QColor(kColSourceBorder), 1));
            p->setBrush(QColor(kColSourceFill));
            p->drawRoundedRect(cardR, 10, 10);

            p->setFont(titleF);
            p->setPen(QColor(kColSourceTitle));
            p->drawText(QRect(x + 10, y + 8, srcInner, titleH),
                        Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, title);

            p->setFont(subF);
            p->setPen(QColor(kColSourceSub));
            p->drawText(QRect(x + 10, y + 8 + titleH + 2, srcInner, subH),
                        Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, sub);

            y += cardH + 6;
        }
        if (sources.size() > maxSources) {
            QFont nf = bodyFont(); nf.setPixelSize(11);
            p->setFont(nf);
            p->setPen(QColor(kColMuted));
            const QString more = QStringLiteral(
                "Showing %1 of %2 sources here — the AI received the full list.")
                .arg(maxSources).arg(sources.size());
            y += 4;
            p->drawText(x, y + QFontMetrics(nf).ascent(), more);
            y += QFontMetrics(nf).height();
        }
    }

    yOut = y;
}

// ============================================================================
//  Tool-call card painter
// ============================================================================
void AiChatDelegate::paintToolCallCard(QPainter* p,
                                       QRect contentRect,
                                       const QVariantMap& metadata,
                                       int& yOut) const
{
    // TODO: PR-2 collapsible state
    const int x = contentRect.left();
    const int w = contentRect.width();
    int y = contentRect.top();

    const int kCardPad = 10;
    const int kAccentW = 3;

    // The whole card occupies measureToolCallCard's returned height
    const int totalH = measureToolCallCard(metadata, w);
    const QRect cardR(x, y, w, totalH);

    // Card background + border
    p->setPen(QPen(QColor(kColToolCardBord), 1));
    p->setBrush(QColor(kColToolCardFill));
    p->drawRoundedRect(cardR, 10, 10);

    // Accent strip on the left (no border, fill colour). Drawn after the
    // rounded rect so it overlays the rounded corners slightly; clip to the
    // card rect's rounded path to keep it tidy.
    {
        QPainterPath clip;
        clip.addRoundedRect(QRectF(cardR), 10, 10);
        p->save();
        p->setClipPath(clip);
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(kColToolAccent));
        p->drawRect(QRect(x, y, kAccentW, totalH));
        p->restore();
    }

    const int innerLeft  = x + kCardPad + kAccentW;
    const int innerRight = x + w - kCardPad;
    const int innerW     = std::max(0, innerRight - innerLeft);
    int cy = y + kCardPad;

    // ---- Header row: icon + tool name + status pill ----
    {
        const QString toolName =
            metadata.value(QStringLiteral("tool_name")).toString();
        const QString status =
            metadata.value(QStringLiteral("status")).toString();
        const double latencyMs =
            metadata.value(QStringLiteral("latency_ms")).toDouble();

        // Icon
        QFont iconF = monoFont(12, true);
        p->setFont(iconF);
        p->setPen(QColor(kColToolName));
        QFontMetrics ifm(iconF);
        const QString icon = QStringLiteral("[tool]");
        const int iconW = ifm.horizontalAdvance(icon);
        const int headerBaseY = cy + ifm.ascent() + (20 - ifm.height()) / 2;
        p->drawText(innerLeft, headerBaseY, icon);

        // Tool name
        const int nameX = innerLeft + iconW + 6;
        p->drawText(nameX, headerBaseY,
                    toolName.isEmpty() ? QStringLiteral("(unnamed)") : toolName);
        const int nameW = ifm.horizontalAdvance(
            toolName.isEmpty() ? QStringLiteral("(unnamed)") : toolName);

        // Status pill (right-aligned)
        const StatusStyle ss = toolStatusStyle(status);
        const QString statusText = status.isEmpty()
            ? QStringLiteral("pending") : status;
        QFont pillF = bodyFont(); pillF.setPixelSize(11); pillF.setBold(true);
        QFontMetrics pfm(pillF);
        const int pillH = pfm.height() + 4;
        const int pillW = pfm.horizontalAdvance(statusText) + 14;
        const int pillX = innerRight - pillW;
        const int pillY = cy + (20 - pillH) / 2;
        const QRect pillR(pillX, pillY, pillW, pillH);
        p->setPen(Qt::NoPen);
        p->setBrush(ss.bg);
        p->drawRoundedRect(pillR, pillH / 2.0, pillH / 2.0);
        p->setFont(pillF);
        p->setPen(ss.fg);
        p->drawText(pillR, Qt::AlignCenter, statusText);

        // Latency suffix
        if (latencyMs > 0.0) {
            QFont lf = bodyFont(); lf.setPixelSize(11);
            p->setFont(lf);
            p->setPen(QColor(kColTimestamp));
            const QString lat = QStringLiteral(" · %1s")
                .arg(latencyMs / 1000.0, 0, 'f', 1);
            QFontMetrics lfm(lf);
            // Place latency immediately right of the tool name when there's
            // room before the pill, else skip it.
            const int latX = nameX + nameW;
            const int latRight = latX + lfm.horizontalAdvance(lat);
            if (latRight + 8 < pillX) {
                p->drawText(latX, headerBaseY, lat);
            }
        }

        cy += 20 + 8;
    }

    // ---- Arguments block ----
    {
        QFont labelF = bodyFont(); labelF.setPixelSize(11); labelF.setBold(true);
        QFontMetrics lfm(labelF);
        p->setFont(labelF);
        p->setPen(QColor(kColMuted));
        p->drawText(innerLeft, cy + lfm.ascent(), QStringLiteral("Arguments:"));
        cy += lfm.height() + 4;

        const QString argsJson = compactJson(
            metadata.value(QStringLiteral("arguments")).toMap());
        QFont monoF = monoFont(11);
        const int jsonInner = std::max(1, innerW - 12);
        const int argsH = wrappedTextHeight(argsJson, monoF, jsonInner);
        const QRect jsonR(innerLeft, cy, innerW, argsH + 12);
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(kColJsonFill));
        p->drawRoundedRect(jsonR, 8, 8);
        p->setFont(monoF);
        p->setPen(QColor(kColJsonText));
        p->drawText(QRect(innerLeft + 6, cy + 6, jsonInner, argsH),
                    Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, argsJson);
        cy += argsH + 12;
    }

    // ---- Result preview block ----
    const QString result =
        metadata.value(QStringLiteral("result_preview")).toString();
    if (!result.isEmpty()) {
        cy += 8;
        QFont labelF = bodyFont(); labelF.setPixelSize(11); labelF.setBold(true);
        QFontMetrics lfm(labelF);
        p->setFont(labelF);
        p->setPen(QColor(kColMuted));
        p->drawText(innerLeft, cy + lfm.ascent(), QStringLiteral("Result:"));
        cy += lfm.height() + 4;

        const QString shown = truncateForDisplay(result, 300);
        QFont monoF = monoFont(11);
        const int jsonInner = std::max(1, innerW - 12);
        const int resH = wrappedTextHeight(shown, monoF, jsonInner);
        const QRect resR(innerLeft, cy, innerW, resH + 12);
        p->setPen(Qt::NoPen);
        p->setBrush(QColor(kColJsonFill));
        p->drawRoundedRect(resR, 8, 8);
        p->setFont(monoF);
        p->setPen(QColor(kColJsonText));
        p->drawText(QRect(innerLeft + 6, cy + 6, jsonInner, resH),
                    Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, shown);
        cy += resH + 12;
    }

    yOut = y + totalH;
}

} // namespace nccs
