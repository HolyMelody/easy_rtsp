#include "AiChatDelegate.h"
#include "AiAnalysisPalette.h"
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
#include <QRegularExpression>
#include <QVariantList>
#include <QElapsedTimer>
#include <QDebug>
#include <atomic>
#include <algorithm>
#include <cmath>
#include <memory>

// ---- TEMP PROFILING (PR-perf-1) -------------------------------------------
// Set to 0 to remove all profiling cost. Reports go to stderr / Qt log.
// Logs:
//   * paint rows whose total time exceeds kPaintThresholdUs microseconds
//   * sizeHint calls whose total time exceeds kHintThresholdUs microseconds
//   * bodyDoc cache hit/miss counters every kSampleEvery calls
//   * width mismatches between sizeHint/paint requests for the same row
#define AI_CHAT_PROFILE 1
static constexpr qint64 kPaintThresholdUs = 2000;   // 2 ms
static constexpr qint64 kHintThresholdUs  = 500;    // 0.5 ms
static constexpr int    kSampleEvery      = 200;    // print every N bodyDoc lookups
// ---------------------------------------------------------------------------

namespace nccs {

#if AI_CHAT_PROFILE
namespace {
std::atomic<int> g_bodyDocHits{0};
std::atomic<int> g_bodyDocMisses{0};
std::atomic<int> g_bodyDocCalls{0};
} // namespace
#endif

namespace {

// All colours come from AiAnalysisPalette so a single ThemeManager mode
// switch flips the whole tab. Don't reintroduce hex literals here.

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

// Escape HTML special characters.
static QString escapeHtml(const QString& s)
{
    QString out;
    out.reserve(s.size());
    for (QChar c : s) {
        switch (c.unicode()) {
        case '&':  out += QStringLiteral("&amp;"); break;
        case '<':  out += QStringLiteral("&lt;"); break;
        case '>':  out += QStringLiteral("&gt;"); break;
        case '"':  out += QStringLiteral("&quot;"); break;
        default:   out += c;
        }
    }
    return out;
}

// Apply inline markdown transforms to an already-HTML-escaped string.
// Handles **bold**, *italic*, `inline code`, ~~strikethrough~~.
static QString inlineMarkdown(const QString& escaped)
{
    QString s = escaped;

    // Inline code: `text`
    s.replace(QRegularExpression(QStringLiteral("`([^`]+)`")),
              QStringLiteral("<code style='background:#F1F5F9;border-radius:3px;padding:1px 4px;font-family:Consolas,monospace;'>\\1</code>"));

    // Bold: **text**
    s.replace(QRegularExpression(QStringLiteral("\\*\\*(.+?)\\*\\*")),
              QStringLiteral("<b>\\1</b>"));

    // Italic: *text* (but not ** which is bold)
    s.replace(QRegularExpression(QStringLiteral("(?<!\\*)\\*(?!\\*)(.+?)(?<!\\*)\\*(?!\\*)")),
              QStringLiteral("<i>\\1</i>"));

    // Strikethrough: ~~text~~
    s.replace(QRegularExpression(QStringLiteral("~~(.+?)~~")),
              QStringLiteral("<s>\\1</s>"));

    return s;
}

// Convert a subset of Markdown to HTML for QTextDocument rendering.
// Handles: **bold**, *italic*, `code`, ```code blocks```, headers (#),
// unordered lists (- / *), and paragraphs.
static QString markdownToHtml(const QString& markdown)
{
    QStringList lines = markdown.split('\n');
    QString html;
    bool inCodeBlock = false;
    bool inList = false;

    for (int i = 0; i < lines.size(); ++i) {
        QString line = lines.at(i);

        // Fenced code block toggle
        if (line.trimmed().startsWith(QStringLiteral("```"))) {
            if (inCodeBlock) {
                html += QStringLiteral("</pre>");
                inCodeBlock = false;
            } else {
                if (inList) { html += QStringLiteral("</ul>"); inList = false; }
                html += QStringLiteral("<pre style='background:#F1F5F9;border-radius:6px;padding:10px;font-family:Consolas,monospace;font-size:12px;'>");
                inCodeBlock = true;
            }
            continue;
        }

        if (inCodeBlock) {
            html += escapeHtml(line) + QStringLiteral("\n");
            continue;
        }

        // Empty line → paragraph break
        if (line.trimmed().isEmpty()) {
            if (inList) { html += QStringLiteral("</ul>"); inList = false; }
            html += QStringLiteral("<br>");
            continue;
        }

        // Headers
        if (line.startsWith(QStringLiteral("### "))) {
            if (inList) { html += QStringLiteral("</ul>"); inList = false; }
            html += QStringLiteral("<b style='font-size:13px;'>") + inlineMarkdown(escapeHtml(line.mid(4))) + QStringLiteral("</b><br>");
            continue;
        }
        if (line.startsWith(QStringLiteral("## "))) {
            if (inList) { html += QStringLiteral("</ul>"); inList = false; }
            html += QStringLiteral("<b style='font-size:14px;'>") + inlineMarkdown(escapeHtml(line.mid(3))) + QStringLiteral("</b><br>");
            continue;
        }
        if (line.startsWith(QStringLiteral("# "))) {
            if (inList) { html += QStringLiteral("</ul>"); inList = false; }
            html += QStringLiteral("<b style='font-size:15px;'>") + inlineMarkdown(escapeHtml(line.mid(2))) + QStringLiteral("</b><br>");
            continue;
        }

        // Horizontal rule
        if (line.trimmed() == QStringLiteral("---") || line.trimmed() == QStringLiteral("***")) {
            if (inList) { html += QStringLiteral("</ul>"); inList = false; }
            html += QStringLiteral("<hr style='border:none;border-top:1px solid #E2E8F0;margin:8px 0;'>");
            continue;
        }

        // Unordered list items
        if (line.trimmed().startsWith(QStringLiteral("- "))
            || line.trimmed().startsWith(QStringLiteral("* "))) {
            if (!inList) { html += QStringLiteral("<ul style='margin:4px 0;padding-left:20px;'>"); inList = true; }
            QString item = line.trimmed().mid(2);
            html += QStringLiteral("<li>") + inlineMarkdown(escapeHtml(item)) + QStringLiteral("</li>");
            continue;
        }

        // Ordered list items (1. 2. etc.)
        {
            static QRegularExpression rxOL(R"(^\s*\d+\.\s+)");
            auto match = rxOL.match(line);
            if (match.hasMatch()) {
                if (!inList) { html += QStringLiteral("<ul style='margin:4px 0;padding-left:20px;list-style-type:decimal;'>"); inList = true; }
                QString item = line.mid(match.capturedLength());
                html += QStringLiteral("<li>") + inlineMarkdown(escapeHtml(item)) + QStringLiteral("</li>");
                continue;
            }
        }

        // Regular paragraph line
        if (inList) { html += QStringLiteral("</ul>"); inList = false; }
        html += inlineMarkdown(escapeHtml(line)) + QStringLiteral("<br>");
    }

    if (inCodeBlock) html += QStringLiteral("</pre>");
    if (inList) html += QStringLiteral("</ul>");
    return html;
}

// Build a configured QTextDocument used both for measurement and paint.
// Markdown for assistant, plain text for everyone else.
std::unique_ptr<QTextDocument> makeBodyDoc(const QString& role,
                                           const QString& content,
                                           int innerWidth)
{
    const auto& pal = aiAnalysisPalette();
    auto doc = std::make_unique<QTextDocument>();
    doc->setDocumentMargin(0);
    doc->setDefaultFont(bodyFont());

    const QColor bodyColor = pal.defaultTextColor(role == "system");
    doc->setDefaultStyleSheet(
        QStringLiteral("body{color:%1; font-size:13px; line-height:1.5;}")
            .arg(bodyColor.name()));

    if (role == "assistant") {
        const QString html = markdownToHtml(content);
        doc->setHtml(html);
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
    m_layoutCache.clear();
    m_docCache.clear();
}

// Cache of pre-built+laid-out QTextDocuments per (row, width).
// Avoids the markdown-parse + text-layout cost on every paint/sizeHint call,
// which was the main cause of scroll jank.
std::shared_ptr<QTextDocument> AiChatDelegate::bodyDoc(
    const QModelIndex& idx, const QString& role, const QString& content,
    int innerWidth) const
{
    const QPersistentModelIndex key(idx);
    auto it = m_docCache.find(key);
#if AI_CHAT_PROFILE
    const int calls = ++g_bodyDocCalls;
    if (it != m_docCache.end()) {
        ++g_bodyDocHits;
    } else {
        ++g_bodyDocMisses;
    }
    if ((calls % kSampleEvery) == 0) {
        const int h = g_bodyDocHits.load();
        const int m = g_bodyDocMisses.load();
        const int total = h + m;
        const double rate = total > 0 ? (100.0 * h / total) : 0.0;
        qDebug().nospace()
            << "[AiChat profile] bodyDoc hits=" << h
            << " misses=" << m
            << " hitrate=" << QString::number(rate, 'f', 1) << "%"
            << " cacheSize=" << m_docCache.size();
    }
#endif
    if (it != m_docCache.end()) {
        auto& doc = it.value();
        // Cheap relayout if width changed; markdown parse is already done.
        if (int(doc->textWidth()) != innerWidth) {
            doc->setTextWidth(innerWidth);
        }
        return doc;
    }
    auto doc = makeBodyDoc(role, content, innerWidth);
    std::shared_ptr<QTextDocument> shared(doc.release());
    // Soft cap to avoid unbounded memory growth on long sessions.
    // LRU would be nicer; for now a generous cap suffices since we hold
    // one doc per row, not per (row,width).
    if (m_docCache.size() > 128) {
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
        L.metaHeight = 0;
        L.paintedBubbleWidth = L.bubbleMaxWidth;
        L.paintedInnerWidth = L.bubbleInnerWidth;
    } else {
        // First pass: lay out at the max width to discover idealWidth and
        // measure metadata. This is the only QTextDocument layout we pay
        // for the row's lifetime (subsequent setTextWidth calls below are
        // cheap when the value doesn't change).
        auto doc = bodyDoc(idx, L.role, L.content, L.bubbleInnerWidth);
        L.metaHeight = measureMetadataHeight(L.metadata, L.bubbleInnerWidth);
        if (L.metaHeight > 0) {
            L.paintedBubbleWidth = L.bubbleMaxWidth;
        } else {
            const int ideal = int(std::ceil(doc->idealWidth())) + 2 * kBubblePadding;
            L.paintedBubbleWidth = std::min(L.bubbleMaxWidth, std::max(60, ideal));
        }
        L.paintedInnerWidth = std::max(0, L.paintedBubbleWidth - 2 * kBubblePadding);
        // Relayout once at the painted width so paint() never has to.
        if (L.paintedInnerWidth != L.bubbleInnerWidth) {
            doc->setTextWidth(L.paintedInnerWidth);
        }
        L.bodyHeight = int(doc->size().height());
    }

    L.bubbleHeight = L.bodyHeight
                   + (L.metaHeight > 0
                          ? kMetaGap + kDividerHeight + L.metaHeight
                          : 0)
                   + 2 * kBubblePadding;

    L.totalHeight = kOuterMarginV + L.badgeHeight + kBadgeGap
                  + L.bubbleHeight + kOuterMarginV;
    return L;
}

const AiChatDelegate::RowLayout& AiChatDelegate::layoutFor(
    const QStyleOptionViewItem& opt, const QModelIndex& idx) const
{
    const CacheKey key(QPersistentModelIndex(idx), opt.rect.width());
    auto it = m_layoutCache.find(key);
    if (it != m_layoutCache.end()) {
        return it.value();
    }
    if (m_layoutCache.size() > 128) {
        m_layoutCache.clear();
    }
    return *m_layoutCache.insert(key, computeLayout(opt, idx));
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
#if AI_CHAT_PROFILE
    QElapsedTimer t; t.start();
    const int wasCached = m_layoutCache.contains(
        CacheKey(QPersistentModelIndex(idx), opt.rect.width())) ? 1 : 0;
#endif
    const RowLayout& L = layoutFor(opt, idx);
    const int w = opt.rect.width();
#if AI_CHAT_PROFILE
    const qint64 us = t.nsecsElapsed() / 1000;
    if (us > kHintThresholdUs) {
        qDebug().nospace() << "[AiChat profile] sizeHint "
            << (wasCached ? "HIT" : "MISS")
            << " row=" << idx.row() << " w=" << w << " " << us << "us";
    }
#endif
    return QSize(w, L.totalHeight);
}

// ============================================================================
//  paint
// ============================================================================
void AiChatDelegate::paint(QPainter* p,
                           const QStyleOptionViewItem& opt,
                           const QModelIndex& idx) const
{
#if AI_CHAT_PROFILE
    QElapsedTimer t; t.start();
    const int hitsBefore = g_bodyDocHits.load();
    const int missesBefore = g_bodyDocMisses.load();
#endif
    p->save();
    p->setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing);

    const RowLayout& L = layoutFor(opt, idx);
    const auto& pal = aiAnalysisPalette();

    // Painted widths are pre-computed by computeLayout so we don't have
    // to touch the QTextDocument again on every frame.
    const int bubbleWidth = L.paintedBubbleWidth;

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
            badgeColor = pal.userBadge;
        } else if (L.role == QLatin1String("system")) {
            badgeWord = QStringLiteral("SYSTEM");
            badgeColor = pal.sysBadge;
        } else {
            badgeWord = QStringLiteral("AI");
            badgeColor = pal.aiBadge;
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
            p->setPen(pal.timestamp);
            p->drawText(badgeX + wordW, badgeBaseY, sep + ts);
        }
    }

    // ---- Bubble background -------------------------------------------------
    const QRect bubbleRect(bubbleX, bubbleY, bubbleWidth, L.bubbleHeight);
    {
        QColor fill, border;
        if (L.role == QLatin1String("user")) {
            fill = pal.userFill; border = pal.userBorder;
        } else if (L.role == QLatin1String("system")) {
            fill = pal.sysFill;  border = pal.sysBorder;
        } else {
            fill = pal.aiFill;   border = pal.aiBorder;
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
        p->setPen(pal.timestamp);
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
        QPalette qpal;
        const QColor textColor = pal.defaultTextColor(L.role == QLatin1String("system"));
        qpal.setColor(QPalette::Text, textColor);
        ctx.palette = qpal;
        doc->documentLayout()->draw(p, ctx);
        p->restore();
        yCursor += int(doc->size().height());
    }

    // ---- Metadata cards ----------------------------------------------------
    if (L.metaHeight > 0) {
        yCursor += kMetaGap;
        // Divider line
        p->setPen(QPen(pal.divider, 1));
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
#if AI_CHAT_PROFILE
    const qint64 us = t.nsecsElapsed() / 1000;
    if (us > kPaintThresholdUs) {
        const int dMiss = g_bodyDocMisses.load() - missesBefore;
        const int dHit = g_bodyDocHits.load() - hitsBefore;
        qDebug().nospace() << "[AiChat profile] paint row="
            << idx.row()
            << " role=" << L.role
            << " w=" << opt.rect.width()
            << " bubbleW=" << L.bubbleMaxWidth
            << " bodyH=" << L.bodyHeight
            << " metaH=" << L.metaHeight
            << " docCalls(h/m)=" << dHit << "/" << dMiss
            << " " << us << "us";
    }
#endif
}

// ============================================================================
//  Diagnosis card painter
// ============================================================================
void AiChatDelegate::paintDiagnosisCard(QPainter* p,
                                        QRect contentRect,
                                        const QVariantMap& metadata,
                                        int& yOut) const
{
    const auto& pal = aiAnalysisPalette();
    const int x = contentRect.left();
    const int w = contentRect.width();
    int y = contentRect.top();

    // "CONFIDENCE" kicker
    {
        QFont kf = kickerFont();
        p->setFont(kf);
        p->setPen(pal.kickerBlue);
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

        p->setPen(QPen(pal.confBorder, 1));
        p->setBrush(pal.confFill);
        p->drawRoundedRect(cardR, 12, 12);

        // label
        p->setFont(lf);
        p->setPen(pal.confTitle);
        QFontMetrics lfm(lf);
        p->drawText(x + 12, y + 10 + lfm.ascent(), label);

        // note
        p->setFont(nf);
        p->setPen(pal.confBody);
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
        p->setPen(pal.muted);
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
        p->setPen(pal.kickerBlue);
        QFontMetrics kfm(kf);
        p->drawText(x, y + kfm.ascent(), QStringLiteral("SOURCES"));
        y += kfm.height() + 4;
    }

    // Source cards
    const QVariantList sources = metadata.value(QStringLiteral("sources")).toList();
    if (sources.isEmpty()) {
        QFont nf = bodyFont();
        p->setFont(nf);
        p->setPen(pal.muted);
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
            p->setPen(QPen(pal.sourceBorder, 1));
            p->setBrush(pal.sourceFill);
            p->drawRoundedRect(cardR, 10, 10);

            p->setFont(titleF);
            p->setPen(pal.sourceTitle);
            p->drawText(QRect(x + 10, y + 8, srcInner, titleH),
                        Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, title);

            p->setFont(subF);
            p->setPen(pal.sourceSub);
            p->drawText(QRect(x + 10, y + 8 + titleH + 2, srcInner, subH),
                        Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, sub);

            y += cardH + 6;
        }
        if (sources.size() > maxSources) {
            QFont nf = bodyFont(); nf.setPixelSize(11);
            p->setFont(nf);
            p->setPen(pal.muted);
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
    const auto& pal = aiAnalysisPalette();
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
    p->setPen(QPen(pal.toolCardBorder, 1));
    p->setBrush(pal.toolCardFill);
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
        p->setBrush(pal.toolAccent);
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
        p->setPen(pal.toolName);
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
            p->setPen(pal.timestamp);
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
        p->setPen(pal.muted);
        p->drawText(innerLeft, cy + lfm.ascent(), QStringLiteral("Arguments:"));
        cy += lfm.height() + 4;

        const QString argsJson = compactJson(
            metadata.value(QStringLiteral("arguments")).toMap());
        QFont monoF = monoFont(11);
        const int jsonInner = std::max(1, innerW - 12);
        const int argsH = wrappedTextHeight(argsJson, monoF, jsonInner);
        const QRect jsonR(innerLeft, cy, innerW, argsH + 12);
        p->setPen(Qt::NoPen);
        p->setBrush(pal.jsonFill);
        p->drawRoundedRect(jsonR, 8, 8);
        p->setFont(monoF);
        p->setPen(pal.jsonText);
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
        p->setPen(pal.muted);
        p->drawText(innerLeft, cy + lfm.ascent(), QStringLiteral("Result:"));
        cy += lfm.height() + 4;

        const QString shown = truncateForDisplay(result, 300);
        QFont monoF = monoFont(11);
        const int jsonInner = std::max(1, innerW - 12);
        const int resH = wrappedTextHeight(shown, monoF, jsonInner);
        const QRect resR(innerLeft, cy, innerW, resH + 12);
        p->setPen(Qt::NoPen);
        p->setBrush(pal.jsonFill);
        p->drawRoundedRect(resR, 8, 8);
        p->setFont(monoF);
        p->setPen(pal.jsonText);
        p->drawText(QRect(innerLeft + 6, cy + 6, jsonInner, resH),
                    Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, shown);
        cy += resH + 12;
    }

    yOut = y + totalH;
}

} // namespace nccs
