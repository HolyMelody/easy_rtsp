#include "ProtocolPieWidget.h"
#include <QPainter>
#include <QtMath>

namespace nccs {

const QColor ProtocolPieWidget::s_colors[] = {
    QColor("#107C10"),  // RTP - green
    QColor("#007AFF"),  // RTSP - blue
    QColor("#D97706"),  // RTCP - orange
    QColor("#86868B"),  // Other - gray
    QColor("#D13438"),  // red
    QColor("#7B61FF"),  // purple
};

ProtocolPieWidget::ProtocolPieWidget(QWidget* parent)
    : QWidget(parent)
{
    setMinimumSize(180, 180);
    setMaximumSize(240, 240);
}

void ProtocolPieWidget::setData(const QMap<QString, double>& distribution)
{
    m_slices.clear();
    m_total = 0;

    static const QStringList order = {"RTP", "RTSP", "RTCP", "Other"};
    int colorIdx = 0;
    for (const auto& key : order) {
        if (distribution.contains(key) && distribution[key] > 0) {
            int count = static_cast<int>(distribution[key]);
            m_slices.append({key, count, s_colors[colorIdx % 6]});
            m_total += count;
        }
        colorIdx++;
    }
    // Add any extra keys not in the standard order
    for (auto it = distribution.constBegin(); it != distribution.constEnd(); ++it) {
        if (!order.contains(it.key()) && it.value() > 0) {
            int count = static_cast<int>(it.value());
            m_slices.append({it.key(), count, s_colors[colorIdx % 6]});
            m_total += count;
            colorIdx++;
        }
    }

    update();
}

void ProtocolPieWidget::clear()
{
    m_slices.clear();
    m_total = 0;
    update();
}

void ProtocolPieWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    int w = width();
    int h = height();
    int size = qMin(w, h) - 20;
    int cx = w / 2;
    int cy = h / 2 - 10;
    int radius = size / 2;

    // Draw background
    painter.fillRect(rect(), QColor("#FFFFFF"));

    if (m_total == 0 || m_slices.isEmpty()) {
        // Empty state
        painter.setPen(QColor("#86868B"));
        painter.setFont(QFont("Segoe UI", 10));
        painter.drawText(rect(), Qt::AlignCenter, "等待数据...");
        return;
    }

    // Draw pie slices
    qreal startAngle = 0.0;
    for (const auto& slice : m_slices) {
        qreal spanAngle = (slice.count * 360.0) / m_total * 16.0;

        painter.setPen(Qt::NoPen);
        painter.setBrush(slice.color);
        painter.drawPie(cx - radius, cy - radius, radius * 2, radius * 2,
                        static_cast<int>(startAngle), static_cast<int>(spanAngle));

        startAngle += spanAngle;
    }

    // Draw center circle (donut effect)
    painter.setBrush(QColor("#FFFFFF"));
    painter.drawEllipse(cx, cy, radius / 2, radius / 2);
    // Wrong: should be centered
    int innerR = radius * 0.45;
    painter.drawEllipse(cx - innerR, cy - innerR, innerR * 2, innerR * 2);

    // Draw total count in center
    painter.setPen(QColor("#1D1D1F"));
    painter.setFont(QFont("Segoe UI", 12, QFont::Bold));
    painter.drawText(QRect(cx - innerR, cy - 14, innerR * 2, 28),
                     Qt::AlignCenter, QString::number(m_total));

    // Draw legend below pie
    int legendY = cy + radius + 8;
    int legendX = 10;
    painter.setFont(QFont("Segoe UI", 9));
    for (const auto& slice : m_slices) {
        if (legendY > h - 5) break;

        // Color dot
        painter.setPen(Qt::NoPen);
        painter.setBrush(slice.color);
        painter.drawEllipse(legendX, legendY + 2, 8, 8);

        // Label + percentage
        qreal pct = (slice.count * 100.0) / m_total;
        painter.setPen(QColor("#333333"));
        painter.drawText(legendX + 12, legendY + 10,
                         QString("%1: %2 (%3%)").arg(slice.label)
                                                 .arg(slice.count)
                                                 .arg(pct, 0, 'f', 1));

        legendX += 90;
        if (legendX > w - 80) {
            legendX = 10;
            legendY += 16;
        }
    }
}

} // namespace nccs
