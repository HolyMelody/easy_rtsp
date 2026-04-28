#include "ProtocolPieWidget.h"
#include <QPainter>
#include <QtMath>
#include <QMap>
#include <QSet>
#include <QPair>

namespace nccs {

// 静态颜色池：包含 40 种互不冲突的颜色
static const QColor s_largePalette[] = {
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
    QColor color = s_largePalette[s_nextColorIndex % 40];
    s_persistentColorMap[proto] = color;
    s_nextColorIndex++;
    return color;
}

ProtocolPieWidget::ProtocolPieWidget(QWidget* parent)
    : QWidget(parent)
{
    setMinimumSize(200, 280);
}

void ProtocolPieWidget::setData(const QMap<QString, double>& distribution)
{
    m_slices.clear();
    m_total = 0;

    // 1. 先计算总数
    for (auto it = distribution.constBegin(); it != distribution.constEnd(); ++it) {
        m_total += static_cast<int>(it.value());
    }

    // 2. 静态顺序列表
    static const QStringList staticOrder = {
        "RTP", "RTSP", "RTCP", "SDP", "data", "SSDP", "MDNS", "HTTP", "TCP", "UDP", "Other"
    };

    QSet<QString> processed;

    // 添加核心协议
    for (const QString& proto : staticOrder) {
        int count = static_cast<int>(distribution.value(proto, 0.0));
        m_slices.append({proto, count, getPersistentColor(proto)});
        processed.insert(proto);
    }

    // 记录新发现的动态协议
    for (auto it = distribution.constBegin(); it != distribution.constEnd(); ++it) {
        if (!processed.contains(it.key()) && !m_extraOrder.contains(it.key())) {
            m_extraOrder.append(it.key());
        }
    }

    // 添加动态协议（即使 0 也会显示）
    for (const QString& proto : m_extraOrder) {
        if (processed.contains(proto)) continue;
        int count = static_cast<int>(distribution.value(proto, 0.0));
        m_slices.append({proto, count, getPersistentColor(proto)});
    }

    update();
}

void ProtocolPieWidget::clear()
{
    m_slices.clear();
    m_extraOrder.clear();
    m_total = 0;
    update();
}

void ProtocolPieWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    if (width() < 50 || height() < 50) return;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    int w = width();
    int h = height();

    painter.fillRect(rect(), QColor("#FFFFFF"));

    int cx = w / 2;
    int cy = 70;                    // 饼图再往上移一点
    int radius = qMin(w - 30, 110) / 2; // 饼图稍小一点，给图例留空间

    if (m_total > 0 && !m_slices.isEmpty()) {
        qreal startAngle = 0.0;
        for (const auto& slice : m_slices) {
            if (slice.count <= 0) continue;
            qreal spanAngle = (static_cast<qreal>(slice.count) * 360.0) / m_total * 16.0;
            painter.setPen(Qt::NoPen);
            painter.setBrush(slice.color);
            painter.drawPie(cx - radius, cy - radius, radius * 2, radius * 2,
                            static_cast<int>(startAngle), static_cast<int>(spanAngle));
            startAngle += spanAngle;
        }

        painter.setBrush(QColor("#FFFFFF"));
        int innerR = static_cast<int>(radius * 0.45);
        painter.drawEllipse(cx - innerR, cy - innerR, innerR * 2, innerR * 2);

        painter.setPen(QColor("#1D1D1F"));
        painter.setFont(QFont("Segoe UI", 9, QFont::Bold));
        painter.drawText(QRect(cx - innerR, cy - 10, innerR * 2, 20),
                         Qt::AlignCenter, QString::number(m_total));
    }

    // 图例：完全静态顺序，不跳变
    int legendY = cy + radius + 10;
    int legendX = 15;
    painter.setFont(QFont("Microsoft YaHei", 9));
    
    for (const auto& slice : m_slices) {
        // 只有当是固定列表中的协议，或者 count > 0 的动态协议才显示
        // 保证前11行位置永远固定
        qreal pct = (m_total > 0) ? (slice.count * 100.0) / m_total : 0;

        // Color square
        painter.setPen(Qt::NoPen);
        painter.setBrush(slice.color);
        painter.drawRoundedRect(legendX, legendY, 10, 10, 2, 2);

        // Label + count + percentage
        painter.setPen(QColor("#333333"));
        QString text = QString("%1: %2 (%3%)").arg(slice.label).arg(slice.count).arg(pct, 0, 'f', 1);
        painter.drawText(legendX + 15, legendY + 10, text);

        legendY += 16; // 紧凑一点，确保11行+动态行能放下
        if (legendY > h - 5) break;
    }
}

} // namespace nccs
