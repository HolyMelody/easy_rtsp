#pragma once

#include <QWidget>
#include <QVariantMap>

namespace nccs {

// Renders a single tool_call card matching the visual used inside the chat
// transcript (paintToolCallCard in AiChatDelegate). One widget per row; the
// Tools side panel installs these via QListWidget::setItemWidget so each
// row picks up its own height + theme-aware repaint.
class AiToolCardWidget : public QWidget {
    Q_OBJECT
public:
    explicit AiToolCardWidget(const QVariantMap& metadata, QWidget* parent = nullptr);

    // Repaint and re-measure when the theme flips.
    void onThemeChanged();

    QSize sizeHint() const override;
    QSize minimumSizeHint() const override { return sizeHint(); }

    // Pre-measure the rendered height for a given outer width without
    // instantiating a widget. Lets the side panel set QListWidgetItem
    // row heights before the widget is laid out.
    static int heightForWidth(const QVariantMap& metadata, int outerWidth);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void recomputeHeight();

    QVariantMap m_metadata;
    int m_cachedHeight = 0;
    int m_cachedWidth = 0;
};

} // namespace nccs
