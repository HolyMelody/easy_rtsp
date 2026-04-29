#include "ProtocolPieWidget.h"
#include <QPainter>
#include <QtMath>
#include <QMap>
#include <QSet>
#include <QPair>
#include <QMouseEvent>
#include <QPainterPath>
#include <cmath>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace nccs {

// 静态颜色池：包含 40 种互不冲突的颜色
const QColor ProtocolPieWidget::s_largePalette[] = {
    QColor("#107C10"), QColor("#007AFF"), QColor("#D97706"), QColor("#7B61FF"),
    QColor("#E84855"), QColor("#00B4D8"), QColor("#F4A261"), QColor("#2D6A4F"),
    QColor("#9B5DE5"), QColor("#F15BB5"), QColor("#86868B"), QColor("#00BBF9"),
    QColor("#FF9F1C"), QColor("#2EC4B6"), QColor("#E71D36"), QColor("#011627"),
    QColor("#F72585"), QColor("#7209B7"), QColor("#3A0CA3"), QColor("#4361EE"),
    QColor("#4CC9F0"), QColor("#8AC926"), QColor("#FF595E"), QColor("#1982C4"),
    QColor("#6A4C93"), QColor("#FFCA3A"), QColor("#5F0F40"), QColor("#9A031E"),
    QColor("#FB8B24"), QColor("#E36414"), QColor("#0F4C5C"), QColor("#540B0E"),
    QColor("#FFD166"), QColor("#06D6A0"), QColor("#118AB2"), QColor("#073B4C"),
    QColor("#EE4266"), QColor("#33CA7F"), QColor("#FFD23F"), QColor("#3BCEAC")
};

// 协议到颜色的永久映射：一旦分配，不再改变
static QMap<QString, QColor> s_persistentColorMap;
static int s_nextColorIndex = 0;

static QColor getPersistentColor(const QString& proto) {
    if (s_persistentColorMap.contains(proto)) {
        return s_persistentColorMap[proto];
    }
    // 按顺序从调色板取色，取完后循环
    QColor color = ProtocolPieWidget::s_largePalette[s_nextColorIndex % 40];
    s_persistentColorMap[proto] = color;
    s_nextColorIndex++;
    return color;
}

ProtocolPieWidget::ProtocolPieWidget(QWidget* parent)
    : QWidget(parent)
    , m_legendContainer(nullptr)
    , m_legendLayout(nullptr)
    , m_scrollArea(nullptr)
{
    setMinimumSize(200, 350);
    setMouseTracking(true);
    setupUi();
}

ProtocolPieWidget::~ProtocolPieWidget()
{
}

void ProtocolPieWidget::setupUi()
{
    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(5, 5, 5, 5);
    mainLayout->setSpacing(5);

    // Spacer for the pie chart area (top half)
    mainLayout->addSpacing(160); 

    // Scroll area for legend (bottom half)
    m_scrollArea = new QScrollArea(this);
    m_scrollArea->setWidgetResizable(true);
    m_scrollArea->setFrameShape(QFrame::NoFrame);
    m_scrollArea->setStyleSheet("background: transparent;");

    m_legendContainer = new QWidget();
    m_legendContainer->setStyleSheet("background: transparent;");
    m_legendLayout = new QVBoxLayout(m_legendContainer);
    m_legendLayout->setContentsMargins(5, 5, 5, 5);
    m_legendLayout->setSpacing(2);
    m_legendLayout->addStretch();

    m_scrollArea->setWidget(m_legendContainer);
    mainLayout->addWidget(m_scrollArea);
}

void ProtocolPieWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (m_total <= 0) return;
    
    int newHoverIndex = -1;
    QPointF pos = event->position();

    // Calculate pie rect (same as in paintEvent)
    int radius = qMin(width(), 150) / 2;
    radius = static_cast<int>(radius * 0.85);
    QRect pieRect = QRect((width() - radius * 2) / 2, 10, radius * 2, radius * 2);

    // Detect mouse on pie slices
    int startAngle = 90 * 16;
    for (int i = 0; i < m_slices.size(); ++i) {
        if (m_slices[i].count <= 0) continue;
        int spanAngle = static_cast<int>(360.0 * m_slices[i].count / m_total * 16);
        
        QPainterPath path;
        path.moveTo(pieRect.center());
        path.arcTo(pieRect, startAngle / 16.0, spanAngle / 16.0);
        path.closeSubpath();

        if (path.contains(pos)) {
            newHoverIndex = i;
            break;
        }
        startAngle += spanAngle;
    }

    if (m_hoveredIndex != newHoverIndex) {
        m_hoveredIndex = newHoverIndex;
        update(); 
    }
}

void ProtocolPieWidget::leaveEvent(QEvent* event)
{
    Q_UNUSED(event);
    if (m_hoveredIndex != -1) {
        m_hoveredIndex = -1;
        update();
    }
}

void ProtocolPieWidget::setData(const QMap<QString, double>& distribution)
{
    m_slices.clear();
    m_total = 0;

    for (auto it = distribution.constBegin(); it != distribution.constEnd(); ++it) {
        m_total += static_cast<int>(it.value());
    }

    static const QStringList staticOrder = {
        "RTP", "RTSP", "RTCP", "SDP", "data", "SSDP", "MDNS", "HTTP", "TCP", "UDP", "Other"
    };

    QSet<QString> processed;
    for (const QString& proto : staticOrder) {
        int count = static_cast<int>(distribution.value(proto, 0.0));
        m_slices.append({proto, count, getPersistentColor(proto)});
        processed.insert(proto);
    }

    for (auto it = distribution.constBegin(); it != distribution.constEnd(); ++it) {
        if (!processed.contains(it.key()) && !m_extraOrder.contains(it.key())) {
            m_extraOrder.append(it.key());
        }
    }

    for (const QString& proto : m_extraOrder) {
        if (processed.contains(proto)) continue;
        int count = static_cast<int>(distribution.value(proto, 0.0));
        m_slices.append({proto, count, getPersistentColor(proto)});
    }

    updateLegend();
    update();
}

void ProtocolPieWidget::updateLegend()
{
    // Clear existing labels
    QLayoutItem* item;
    while ((item = m_legendLayout->takeAt(0)) != nullptr) {
        if (item->widget()) {
            item->widget()->deleteLater();
        }
        delete item;
    }

    for (int i = 0; i < m_slices.size(); ++i) {
        const auto& slice = m_slices[i];
        if (slice.count <= 0 && !m_extraOrder.contains(slice.label)) continue;

        double pct = (m_total > 0) ? (100.0 * slice.count / m_total) : 0.0;
        QString text = QString("%1: %2 (%3%)").arg(slice.label).arg(slice.count).arg(pct, 0, 'f', 1);

        QLabel* label = new QLabel(text);
        label->setStyleSheet(QString("color: %1; font-weight: bold; font-size: 11px;").arg(slice.color.name()));
        m_legendLayout->insertWidget(m_legendLayout->count() - 1, label);
    }
    m_legendLayout->addStretch();
}

void ProtocolPieWidget::clear()
{
    m_slices.clear();
    m_extraOrder.clear();
    m_total = 0;
    updateLegend();
    update();
}

void ProtocolPieWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    if (width() < 50 || height() < 50) return;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    int radius = qMin(width(), 150) / 2;
    radius = static_cast<int>(radius * 0.85);
    QRect pieRect = QRect((width() - radius * 2) / 2, 10, radius * 2, radius * 2);

    if (m_total > 0) {
        int startAngle = 90 * 16;
        for (int i = 0; i < m_slices.size(); ++i) {
            const auto& slice = m_slices[i];
            if (slice.count <= 0) continue;
            int spanAngle = static_cast<int>(360.0 * slice.count / m_total * 16);
            
            QPainterPath path;
            path.moveTo(pieRect.center());
            path.arcTo(pieRect, startAngle / 16.0, spanAngle / 16.0);
            path.closeSubpath();

            bool isHovered = (m_hoveredIndex == i);
            painter.setBrush(slice.color);
            painter.setPen(Qt::NoPen);
            
            if (isHovered) {
                painter.setPen(QPen(slice.color.lighter(130), 4));
                QRectF glowRect = QRectF(pieRect).adjusted(-2, -2, 2, 2);
                painter.drawArc(glowRect, startAngle, spanAngle);
                painter.setPen(Qt::NoPen);
            }
            
            painter.drawPath(path);
            startAngle += spanAngle;
        }
    } else {
        painter.setBrush(QColor("#f0f0f0"));
        painter.setPen(QPen(QColor("#cccccc"), 1, Qt::DashLine));
        painter.drawEllipse(pieRect);
    }
}

} // namespace nccs
