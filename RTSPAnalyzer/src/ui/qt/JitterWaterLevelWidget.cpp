#include "ui/qt/JitterWaterLevelWidget.h"

#include "ui/qt/DesignTokens.h"

#include <QPainter>

namespace nccs {

namespace {
namespace c = nccs::tokens::color::chart;
namespace cc = nccs::tokens::color;
} // namespace

void JitterWaterLevelWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    const QRect bounds = rect().adjusted(5, 5, -5, -5);

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(c::canvasBg));
    painter.drawRoundedRect(bounds, 8, 8);

    if (bounds.width() > 10) {
        QLinearGradient grad(bounds.topLeft(), bounds.topRight());
        if (m_level > 0.6) {
            grad.setColorAt(0, QColor(c::healthy));
            grad.setColorAt(1, QColor(c::healthy).lighter(115));
        } else if (m_level > 0.3) {
            grad.setColorAt(0, QColor(c::damaged));
            grad.setColorAt(1, QColor(c::damaged).lighter(115));
        } else {
            grad.setColorAt(0, QColor(c::critical));
            grad.setColorAt(1, QColor(c::critical).lighter(115));
        }

        const int waterWidth = static_cast<int>(bounds.width() * m_level);
        if (waterWidth > 0) {
            const QRect waterRect = bounds.adjusted(0, 0, -(bounds.width() - waterWidth), 0);
            painter.setBrush(grad);
            painter.drawRoundedRect(waterRect, 8, 8);
        }
    }

    if (m_maxBufferMs > 0.0) {
        const double threshold = 200.0 / m_maxBufferMs;
        const int thresholdX = bounds.left() + static_cast<int>(bounds.width() * (1.0 - threshold));
        painter.setPen(QPen(QColor(c::critical), 2, Qt::DashLine));
        painter.drawLine(thresholdX, bounds.top() - 2, thresholdX, bounds.bottom() + 2);
    }

    painter.setPen(QColor(cc::textPrimary));
    painter.setFont(QFont("Segoe UI", 10, QFont::Bold));
    painter.drawText(bounds, Qt::AlignCenter,
        QString("Jitter: %1ms | Buffer Level: %2ms")
            .arg(m_jitterMs, 0, 'f', 1)
            .arg(m_maxBufferMs - m_jitterMs, 0, 'f', 1));

    if (m_level < 0.2) {
        painter.setPen(QColor(c::critical));
        painter.drawText(bounds.adjusted(0, 40, 0, 0), Qt::AlignCenter, "Buffer Level Low");
    }
}

} // namespace nccs
