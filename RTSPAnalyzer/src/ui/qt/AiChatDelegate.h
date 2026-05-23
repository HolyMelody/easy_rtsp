#pragma once

#include <QStyledItemDelegate>
#include <QHash>
#include <QPersistentModelIndex>
#include <QPair>
#include <memory>

QT_BEGIN_NAMESPACE
class QPainter;
class QStyleOptionViewItem;
class QModelIndex;
class QTextDocument;
QT_END_NAMESPACE

namespace nccs {

/**
 * @brief Chat-bubble delegate for the AI conversation view.
 *
 * Visuals are hard-coded for the light theme (PR-1). PR-2 will route
 * colors through UiTheme / DesignTokens.
 *
 * The delegate paints:
 *   - A role badge ("YOU"/"AI"/"SYSTEM" + timestamp)
 *   - A rounded bubble whose width adapts to the viewport
 *   - Assistant content rendered as markdown via QTextDocument
 *   - Optional metadata cards (diagnosis_result, tool_call)
 *
 * Height is cached per (QPersistentModelIndex, available-width) so
 * scrolling doesn't pay the layout cost twice. Call invalidateCache()
 * from the host page when the viewport width changes.
 */
class AiChatDelegate : public QStyledItemDelegate {
    Q_OBJECT
public:
    explicit AiChatDelegate(QObject* parent = nullptr);

    void paint(QPainter* painter,
               const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;

    QSize sizeHint(const QStyleOptionViewItem& option,
                   const QModelIndex& index) const override;

    /** Wipe the per-row layout cache. Call on viewport resize. */
    void invalidateCache();

private:
    // --- Outer layout constants -------------------------------------------
    static constexpr int kOuterMarginV = 12; // top/bottom
    static constexpr int kOuterMarginH = 16; // left/right
    static constexpr int kBubblePadding = 12;
    static constexpr int kBadgeHeight = 14;
    static constexpr int kBadgeGap = 4;
    static constexpr int kMetaGap = 8;
    static constexpr int kDividerHeight = 1;
    static constexpr int kMaxSourcesShown = 6;

    // Per-role max-width ratios (multiplied by available width)
    static constexpr double kUserMaxW = 0.78;
    static constexpr double kAiMaxW = 0.82;
    static constexpr double kSysMaxW = 0.90;

    // Helper struct describing the geometry of a single row, computed
    // once per paint/sizeHint so the two stay in lock-step.
    struct RowLayout {
        QString role;
        QString content;
        QString timestamp;
        QVariantMap metadata;
        bool isThinking = false;

        int availableWidth = 0;   // option.rect.width() - 2*outerH
        int bubbleMaxWidth = 0;   // role-specific cap
        int bubbleInnerWidth = 0; // bubbleMaxWidth - 2*padding

        int badgeHeight = 0;
        int bodyHeight = 0;
        int metaHeight = 0;
        int bubbleHeight = 0;
        int totalHeight = 0;
        // Visual shrink-to-fit width chosen by paint(): cached so we
        // don't ask the QTextDocument for idealWidth() on every frame.
        int paintedBubbleWidth = 0;
        int paintedInnerWidth = 0;
    };

    RowLayout computeLayout(const QStyleOptionViewItem& option,
                            const QModelIndex& index) const;
    // Memoized wrapper around computeLayout, keyed by (idx, row width).
    const RowLayout& layoutFor(const QStyleOptionViewItem& option,
                               const QModelIndex& index) const;
    int measureMetadataHeight(const QVariantMap& metadata, int innerWidth) const;
    void paintDiagnosisCard(QPainter* p,
                            QRect contentRect,
                            const QVariantMap& metadata,
                            int& yOut) const;
    void paintToolCallCard(QPainter* p,
                           QRect contentRect,
                           const QVariantMap& metadata,
                           int& yOut) const;
    int measureDiagnosisCard(const QVariantMap& metadata, int innerWidth) const;
    int measureToolCallCard(const QVariantMap& metadata, int innerWidth) const;

    // Cache: keyed by (row, width) for height; by row only for body doc
    // (width is mutated via setTextWidth on the cached doc since markdown
    // parsing is the costly part, not relayout).
    using CacheKey = QPair<QPersistentModelIndex, int>;
    mutable QHash<CacheKey, RowLayout> m_layoutCache;
    mutable QHash<QPersistentModelIndex, std::shared_ptr<QTextDocument>> m_docCache;

    // Builds or returns a cached body QTextDocument. Same doc reused for
    // measurement (sizeHint, computeLayout) and paint to avoid re-running
    // markdown parsing + text layout on every scroll frame. Adjusts the
    // doc's textWidth to the requested value before returning.
    std::shared_ptr<QTextDocument> bodyDoc(const QModelIndex& idx,
                                           const QString& role,
                                           const QString& content,
                                           int innerWidth) const;
};

} // namespace nccs
