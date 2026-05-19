#include "SequenceDiagramWidget.h"
#include <QPainter>
#include <QPaintEvent>
#include <QScrollBar>
#include <QFontMetrics>

namespace nccs {

namespace {

QString stateLabel(const SignalingRecord& rec)
{
    const QString method = rec.method.trimmed().toUpper();
    if (method == "GET_PARAMETER") {
        return "control keepalive";
    }
    if (method == "OPTIONS" && rec.statusCode == 0 && rec.rawBody.isEmpty()) {
        return "control keepalive";
    }
    if (rec.statusCode >= 400) {
        return QString("control error %1").arg(rec.statusCode);
    }
    if (method == "DESCRIBE" && rec.statusCode >= 200 && rec.statusCode < 300) {
        return "control wait setup";
    }
    if (method == "SETUP" && rec.statusCode >= 200 && rec.statusCode < 300) {
        return "control wait play";
    }
    if (method == "PLAY" && rec.statusCode >= 200 && rec.statusCode < 300) {
        return "control wait first rtp";
    }
    if (method == "OPTIONS") {
        return "control wait describe";
    }
    if (rec.statusCode >= 200 && rec.statusCode < 300) {
        return "control ok";
    }
    return "control active";
}

} // namespace

SequenceDiagramWidget::SequenceDiagramWidget(QWidget* parent)
    : QWidget(parent)
{
    setMinimumHeight(300);
}

void SequenceDiagramWidget::setRecords(const QVector<SignalingRecord>& records)
{
    m_records = records;
    update(); // trigger repaint
}

void SequenceDiagramWidget::clear()
{
    m_records.clear();
    update();
}

void SequenceDiagramWidget::onHideKeepAliveToggled(bool hide)
{
    m_hideKeepAlive = hide;
    update();
}

void SequenceDiagramWidget::mousePressEvent(QMouseEvent* event)
{
    for (const auto& area : m_clickAreas) {
        if (area.rect.contains(event->pos())) {
            if (area.recordIndex >= 0 && area.recordIndex < m_records.size()) {
                emit recordSelected(m_records[area.recordIndex]);
                update(); // Could highlight the selected one
            }
            return;
        }
    }
    QWidget::mousePressEvent(event);
}

void SequenceDiagramWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);

    m_clickAreas.clear(); // Clear old areas

    const int w = width();
    const int h = height();

    // Background
    p.fillRect(rect(), QColor("#FFFFFF"));

    // Layout constants
    const int leftX = 160;      // Client lifeline X
    const int rightX = w - 160; // Server lifeline X
    const int topY = 60;        // Start Y for messages
    const int rowHeight = 48;   // Vertical spacing per message
    const int headerH = 40;     // Participant box height

    // Draw participant boxes
    auto drawParticipant = [&](int x, const QString& name, const QColor& color) {
        p.setPen(QPen(color, 2));
        p.setBrush(color.lighter(180));
        p.drawRoundedRect(x - 60, 8, 120, headerH, 6, 6);
        p.setPen(QColor("#1D1D1F"));
        QFont font("Segoe UI", 12, QFont::Bold);
        p.setFont(font);
        p.drawText(QRect(x - 60, 8, 120, headerH), Qt::AlignCenter, name);
    };

    drawParticipant(leftX, "Client", QColor("#0078D4"));
    drawParticipant(rightX, "Server", QColor("#107C10"));

    // Draw lifelines (dashed vertical lines)
    QPen dashPen(QColor("#B0B0B0"), 1, Qt::DashLine);
    p.setPen(dashPen);
    p.drawLine(leftX, headerH + 8, leftX, h);
    p.drawLine(rightX, headerH + 8, rightX, h);

    if (m_records.isEmpty()) {
        // Empty state message
        p.setPen(QColor("#888888"));
        QFont font("Segoe UI", 11);
        p.setFont(font);
        p.drawText(rect(), Qt::AlignCenter, "等待捕获信令...\n\n点击「开始分析」连接 RTSP 流");
        return;
    }

    // Draw messages
    QFont labelFont("Segoe UI", 10);
    QFont smallFont("Segoe UI", 8);
    int y = topY;

    for (int i = 0; i < m_records.size(); ++i) {
        const auto& rec = m_records[i];
        const bool keepAlive = (rec.method.trimmed().toUpper() == "GET_PARAMETER")
            || (rec.method.trimmed().toUpper() == "OPTIONS" && rec.statusCode == 0 && rec.rawBody.isEmpty());

        // --- Noise Reduction: Keep-Alive folding ---
        if (m_hideKeepAlive && keepAlive) {
            continue;
        }

        // Build label
        QString methodLabel = rec.method.trimmed().isEmpty() ? QString("STATUS %1").arg(rec.statusCode) : rec.method.trimmed().toUpper();
        if (rec.statusCode > 0) {
            methodLabel = QString("%1 %2").arg(rec.statusCode).arg(methodLabel);
        }
        QString label = methodLabel;
        const QString state = stateLabel(rec);
        if (!state.isEmpty()) {
            label += QString("\n%1").arg(state);
        }
        if (keepAlive) {
            label = QString("CONTROL KEEPALIVE\n%1").arg(state);
        }

        // Choose colors based on direction
        bool isRequest = (rec.direction == "C->S");
        QColor arrowColor = isRequest ? QColor("#0078D4") : QColor("#107C10");
        QColor bgColor = isRequest ? QColor("#E8F4FD") : QColor("#E8F5E9");
        if (keepAlive) {
            arrowColor = QColor("#6B7280");
            bgColor = QColor("#F3F4F6");
        }

        // Draw arrow line
        int fromX = isRequest ? leftX : rightX;
        int toX = isRequest ? rightX : leftX;

        p.setPen(QPen(arrowColor, 2));
        p.drawLine(fromX, y, toX, y);

        // Draw arrowhead
        int arrowSize = 8;
        int dir = isRequest ? 1 : -1; // direction of arrowhead
        if (rec.statusCode > 0) {
            // Dashed response arrow
            p.setPen(QPen(arrowColor, 2, Qt::DashLine));
            p.drawLine(fromX, y, toX, y);
        }

        // Arrowhead
        p.setPen(QPen(arrowColor, 2));
        p.setBrush(arrowColor);
        QPolygon arrowHead;
        arrowHead << QPoint(toX, y)
                  << QPoint(toX - dir * arrowSize, y - arrowSize / 2)
                  << QPoint(toX - dir * arrowSize, y + arrowSize / 2);
        p.drawPolygon(arrowHead);

        // Label background pill
        p.setFont(labelFont);
        QFontMetrics fm(labelFont);
        const QRect textBounds = fm.boundingRect(QRect(0, 0, 280, 200), Qt::TextWordWrap, label);
        int textW = qMax(110, textBounds.width() + 16);
        int textH = qMax(fm.height() + 8, textBounds.height() + 10);
        int labelX = (leftX + rightX) / 2 - textW / 2;
        int labelY = y - textH / 2 - 2;

        p.setPen(Qt::NoPen);
        p.setBrush(bgColor);
        const QRect labelRect(labelX, labelY, textW, textH);
        p.drawRoundedRect(labelRect, 4, 4);

        // Label text
        p.setPen(arrowColor.darker(120));
        p.setFont(labelFont);
        p.drawText(labelRect, Qt::AlignCenter | Qt::TextWordWrap, label);

        // Store click area for linkage
        m_clickAreas.append({ labelRect, i });

        // Timestamp annotation
        p.setPen(QColor("#999999"));
        p.setFont(smallFont);
        QString tsText = QString("+%1ms").arg(rec.timestampMs);
        
        // RTT Visual Insight
        if (rec.latencyMs > 0) {
            tsText += QString(" (RTT:%1ms)").arg(rec.latencyMs);
            if (rec.latencyMs > 1000) {
                p.setPen(QColor("#FF9500")); // Warning color for high RTT
            }
        }
        if (keepAlive) {
            tsText += " [keepalive]";
        }
        p.drawText(leftX - 55, y + 4, tsText);

        y += rowHeight;

        // If we're running out of space, stop drawing
        if (y > h - 20) break;
    }
}

} // namespace nccs
