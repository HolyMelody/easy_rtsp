#include "NativeFlowWidget.h"
#include "ui/qt/DesignTokens.h"
#include <QPainter>
#include <QVBoxLayout>

namespace nccs {

NativeFlowWidget::NativeFlowWidget(QWidget* parent)
    : QWidget(parent)
{
    m_vScrollBar = new QScrollBar(Qt::Vertical, this);
    m_vScrollBar->hide();
    
    connect(m_vScrollBar, &QScrollBar::valueChanged, this, [this](int){ update(); });
    
    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);
}

void NativeFlowWidget::addRecord(const SignalingRecord& record)
{
    VisualRecord vr;
    vr.timestampMs = record.timestampMs;
    vr.direction = record.direction;
    vr.isSignaling = true;
    
    if (record.statusCode > 0) {
        vr.label = QString("%1 %2").arg(record.statusCode).arg(record.statusText);
        vr.color = (record.statusCode >= 400) ? Qt::red : m_serverColor;
    } else {
        vr.label = record.method;
        vr.color = m_clientColor;
    }
    
    m_visualRecords.append(vr);
    updateScrollRange();
    update();
}

void NativeFlowWidget::setRecords(const QVector<SignalingRecord>& records)
{
    m_visualRecords.clear();
    for (const auto& rec : records) {
        VisualRecord vr;
        vr.timestampMs = rec.timestampMs;
        vr.direction = rec.direction;
        vr.isSignaling = true;
        if (rec.statusCode > 0) {
            vr.label = QString("%1 %2").arg(rec.statusCode).arg(rec.statusText);
            vr.color = (rec.statusCode >= 400) ? Qt::red : m_serverColor;
        } else {
            vr.label = rec.method;
            vr.color = m_clientColor;
        }
        m_visualRecords.append(vr);
    }
    updateScrollRange();
    update();
}

void NativeFlowWidget::addPacketSummary(const PacketSummary& packet)
{
    // Filter for interesting packets (e.g. RTCP, specific ICMP/DNS etc. if needed)
    // For now, let's just add RTCP as it's part of the flow
    if (packet.protocol != "RTCP") return;

    VisualRecord vr;
    vr.timestampMs = (qint64)(packet.timestamp * 1000);
    // Rough heuristic for direction based on IP if possible, 
    // but PacketSummary might need more info.
    // For now, assume probe knows direction or we just show it.
    vr.direction = "S->C"; // Default for RTCP reports usually
    vr.label = QString("[%1] %2").arg(packet.protocol).arg(packet.info);
    vr.isSignaling = false;
    vr.color = QColor(nccs::tokens::color::chart::rtcp); // amber-500 for RTCP
    
    m_visualRecords.append(vr);
    updateScrollRange();
    update();
}

void NativeFlowWidget::clear()
{
    m_visualRecords.clear();
    updateScrollRange();
    update();
}

void NativeFlowWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    int w = width();
    int h = height();
    int clientX = m_laneMargin;
    int serverX = w - m_laneMargin;
    
    // 1. Draw Background & Lanes
    painter.fillRect(rect(), m_bgColor);
    
    QPen linePen(m_lineColor, 2, Qt::DashLine);
    painter.setPen(linePen);
    painter.drawLine(clientX, m_headerHeight, clientX, h);
    painter.drawLine(serverX, m_headerHeight, serverX, h);
    
    // 2. Draw Headers
    painter.setPen(Qt::NoPen);
    painter.setBrush(m_clientColor);
    painter.drawRoundedRect(clientX - 40, 10, 80, 30, 5, 5);
    painter.setBrush(m_serverColor);
    painter.drawRoundedRect(serverX - 40, 10, 80, 30, 5, 5);
    
    painter.setPen(Qt::white);
    painter.setFont(QFont("Segoe UI", 10, QFont::Bold));
    painter.drawText(clientX - 40, 10, 80, 30, Qt::AlignCenter, "Client");
    painter.drawText(serverX - 40, 10, 80, 30, Qt::AlignCenter, "Server");
    
    // 3. Draw Records
    int startIdx = m_vScrollBar->value();
    int visibleRows = (h - m_headerHeight) / m_rowHeight + 1;
    int endIdx = qMin(startIdx + visibleRows, (int)m_visualRecords.size());
    
    painter.setFont(QFont("Consolas", 9));
    for (int i = startIdx; i < endIdx; ++i) {
        const auto& rec = m_visualRecords[i];
        int y = m_headerHeight + (i - startIdx) * m_rowHeight + m_rowHeight / 2;
        
        bool isRequest = (rec.direction == "C->S");
        
        // Draw Arrow Line
        QPen arrowPen(rec.color, rec.isSignaling ? 1.5 : 1.0);
        if (!rec.isSignaling) arrowPen.setStyle(Qt::DotLine);
        painter.setPen(arrowPen);
        
        if (isRequest) {
            painter.drawLine(clientX, y, serverX - 5, y);
            // Arrow head
            QPolygon head;
            head << QPoint(serverX, y) << QPoint(serverX - 8, y - 4) << QPoint(serverX - 8, y + 4);
            painter.setBrush(rec.color);
            painter.drawPolygon(head);
        } else {
            painter.drawLine(serverX, y, clientX + 5, y);
            // Arrow head
            QPolygon head;
            head << QPoint(clientX, y) << QPoint(clientX + 8, y - 4) << QPoint(clientX + 8, y + 4);
            painter.setBrush(rec.color);
            painter.drawPolygon(head);
        }
        
        // Draw Text Label
        painter.setPen(Qt::black);
        QRect textRect(clientX + 20, y - 18, serverX - clientX - 40, 15);
        painter.drawText(textRect, Qt::AlignCenter, rec.label);
        
        // Draw Timestamp
        painter.setPen(Qt::gray);
        painter.setFont(QFont("Consolas", 8));
        painter.drawText(clientX - 75, y + 5, QString::number(rec.timestampMs) + "ms");
        painter.setFont(QFont("Consolas", 9)); // Restore font
    }
}

void NativeFlowWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    m_vScrollBar->setGeometry(width() - 16, 0, 16, height());
    updateScrollRange();
}

void NativeFlowWidget::wheelEvent(QWheelEvent* event)
{
    int delta = event->angleDelta().y();
    m_vScrollBar->setValue(m_vScrollBar->value() - delta / 120);
    event->accept();
}

void NativeFlowWidget::mousePressEvent(QMouseEvent* event)
{
    // Future: Click arrow to show detail
    QWidget::mousePressEvent(event);
}

void NativeFlowWidget::updateScrollRange()
{
    int visibleRows = (height() - m_headerHeight) / m_rowHeight;
    int maxScroll = qMax(0, (int)m_visualRecords.size() - visibleRows);
    m_vScrollBar->setRange(0, maxScroll);
    m_vScrollBar->setPageStep(visibleRows);
    m_vScrollBar->setVisible(maxScroll > 0);
}

} // namespace nccs
