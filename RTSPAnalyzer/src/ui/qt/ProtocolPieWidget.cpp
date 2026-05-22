#include "ProtocolPieWidget.h"
#include "ui/qt/DesignTokens.h"
#include <QPainter>
#include <QtMath>
#include <QMap>
#include <QSet>
#include <QPair>
#include <QMouseEvent>
#include <QPainterPath>
#include <QCryptographicHash>
#include <cmath>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

namespace nccs {

// 闈欐€侀鑹叉睜锛氬寘鍚?40 绉嶄簰涓嶅啿绐佺殑棰滆壊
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

// 鍗忚鍒伴鑹茬殑姘镐箙鏄犲皠锛氫竴鏃﹀垎閰嶏紝涓嶅啀鏀瑰彉
static QMap<QString, QColor> s_persistentColorMap;
static int s_nextColorIndex = 0;

static QColor getPersistentColor(const QString& proto) {
    if (s_persistentColorMap.contains(proto)) {
        return s_persistentColorMap[proto];
    }
    // 鎸夐『搴忎粠璋冭壊鏉垮彇鑹诧紝鍙栧畬鍚庡惊鐜?
    QColor color = s_largePalette[s_nextColorIndex % 40];
    s_persistentColorMap[proto] = color;
    s_nextColorIndex++;
    return color;
}

ProtocolPieWidget::ProtocolPieWidget(QWidget* parent)
    : QWidget(parent)
{
    setMinimumSize(200, 280);
    setMouseTracking(true); // 蹇呴』寮€鍚紝鍚﹀垯 mouseMoveEvent 鍙湁鍦ㄦ寜涓嬮紶鏍囨椂鎵嶈Е鍙?
}

void ProtocolPieWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (m_total <= 0) return;
    
    int newHoverIndex = -1;
    QPointF pos = event->position(); // 浣跨敤娴偣鍧愭爣鏇寸簿鍑?

    // 1. 瀹炴椂绮惧噯璁＄畻褰撳墠甯冨眬涓嬬殑鍚勪釜鍖哄煙浣嶇疆
    bool isNarrow = width() < 280;
    int radius;
    QRect pieRect;
    int legendX, legendY, itemHeight;

    if (isNarrow) {
        radius = static_cast<int>(qMin(width(), height() / 2) / 2 * 0.85);
        pieRect = QRect((width() - radius * 2) / 2, 10, radius * 2, radius * 2);
        legendX = 15;
        legendY = pieRect.bottom() + 15;
        itemHeight = qBound(12, (height() - legendY) / 12, 18);
    } else {
        int legendWidth = qBound(100, width() / 3, 180);
        int pieAreaWidth = width() - legendWidth - 30;
        radius = static_cast<int>(qMin(pieAreaWidth, height() - 40) / 2 * 0.9);
        pieRect = QRect(20, (height() - radius * 2) / 2, radius * 2, radius * 2);
        legendX = pieRect.right() + 25;
        legendY = pieRect.top();
        itemHeight = qBound(14, height() / 15, 22);
    }

    // 2. 妫€娴嬮紶鏍囨槸鍚﹀湪楗煎浘鍧椾笂 (鏀圭敤 QPainterPath 鍍忕礌绾х鎾炴娴嬶紝瑙ｅ喅楂樺垎灞忓拰鍧愭爣婕傜Щ)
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

    // 3. 妫€娴嬮紶鏍囨槸鍚﹀湪鍥句緥鏂囧瓧涓?
    if (newHoverIndex == -1 && pos.x() >= legendX - 10 && pos.x() <= width()) {
        int idx = static_cast<int>((pos.y() - legendY) / itemHeight);
        if (idx >= 0 && idx < m_slices.size()) {
            newHoverIndex = idx;
        }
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
    QByteArray keyBytes;
    keyBytes.reserve(distribution.size() * 24);
    for (auto it = distribution.constBegin(); it != distribution.constEnd(); ++it) {
        keyBytes.append(it.key().toUtf8());
        keyBytes.append(':');
        keyBytes.append(QByteArray::number(it.value(), 'f', 3));
        keyBytes.append('|');
    }
    const QString nextKey = QString::fromLatin1(QCryptographicHash::hash(keyBytes, QCryptographicHash::Sha1).toHex());
    if (nextKey == m_lastDistributionKey) {
        return;
    }
    m_lastDistributionKey = nextKey;
    m_lastDistribution = distribution;
    m_slices.clear();
    m_total = 0;

    // 1. 鍏堣绠楁€绘暟
    for (auto it = distribution.constBegin(); it != distribution.constEnd(); ++it) {
        m_total += static_cast<int>(it.value());
    }

    // 2. 闈欐€侀『搴忓垪琛?
    static const QStringList staticOrder = {
        "RTP", "RTSP", "RTCP", "SDP", "data", "SSDP", "MDNS", "HTTP", "TCP", "UDP", "Other"
    };

    QSet<QString> processed;

    // 娣诲姞鏍稿績鍗忚
    for (const QString& proto : staticOrder) {
        int count = static_cast<int>(distribution.value(proto, 0.0));
        m_slices.append({proto, count, getPersistentColor(proto)});
        processed.insert(proto);
    }

    // 璁板綍鏂板彂鐜扮殑鍔ㄦ€佸崗璁?
    for (auto it = distribution.constBegin(); it != distribution.constEnd(); ++it) {
        if (!processed.contains(it.key()) && !m_extraOrder.contains(it.key())) {
            m_extraOrder.append(it.key());
        }
    }

    // 娣诲姞鍔ㄦ€佸崗璁紙鍗充娇 0 涔熶細鏄剧ず锛?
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
    m_lastDistribution.clear();
    m_lastDistributionKey.clear();
    update();
}

void ProtocolPieWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    if (width() < 50 || height() < 50) return;

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);

    // 1. 鍝嶅簲寮忓竷灞€鍐崇瓥
    bool isNarrow = width() < 280; // 绐勫睆鍒ゆ柇闃堝€?
    
    int radius;
    QRect pieRect;
    int legendX, legendY, itemHeight, fontSize;

    if (isNarrow) {
        // --- 绐勫睆妯″紡锛氫笂涓嬪竷灞€ ---
        radius = qMin(width(), height() / 2) / 2;
        radius = static_cast<int>(radius * 0.85);
        pieRect = QRect((width() - radius * 2) / 2, 10, radius * 2, radius * 2);
        
        legendX = 15;
        legendY = pieRect.bottom() + 15;
        itemHeight = qBound(12, (height() - legendY) / 12, 18);
        fontSize = qBound(7, height() / 60, 9);
    } else {
        // --- 瀹藉睆妯″紡锛氬乏鍙冲竷灞€ ---
        int legendWidth = qBound(100, width() / 3, 180);
        int pieAreaWidth = width() - legendWidth - 30;
        radius = qMin(pieAreaWidth, height() - 40) / 2;
        radius = static_cast<int>(radius * 0.9);
        
        pieRect = QRect(20, (height() - radius * 2) / 2, radius * 2, radius * 2);
        legendX = pieRect.right() + 25;
        legendY = pieRect.top();
        itemHeight = qBound(14, height() / 15, 22);
        fontSize = qBound(8, height() / 40, 10);
    }

    // 2. 缁樺埗楗煎浘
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
                // 浼樺寲楂樹寒锛氭敼涓哄鍦堝彂鍏夋晥鏋滐紝涓嶄娇鐢?translate 鐗╃悊浣嶇Щ
                painter.setPen(QPen(slice.color.lighter(130), 4));
                QRectF glowRect = QRectF(pieRect).adjusted(-2, -2, 2, 2);
                painter.drawArc(glowRect, startAngle, spanAngle);
                painter.setPen(Qt::NoPen);
            }
            
            painter.drawPath(path);
            startAngle += spanAngle;
        }
    } else {
        painter.setBrush(QColor(nccs::tokens::color::surfaceMuted));
        painter.setPen(QPen(QColor(nccs::tokens::color::strokeDefault), 1, Qt::DashLine));
        painter.drawEllipse(pieRect);
    }

    // 3. 缁樺埗鍝嶅簲瑙嗗浘鍥句緥
    QFont font = painter.font();
    font.setPointSize(fontSize);
    painter.setFont(font);

    for (int i = 0; i < m_slices.size(); ++i) {
        const auto& slice = m_slices[i];
        if (legendY + itemHeight > height()) break;

        bool isHovered = (m_hoveredIndex == i);

        // 楂樹寒鏃跺鍔犱竴涓祬钃濊壊鑳屾櫙姘旀场
        if (isHovered) {
            painter.setBrush(QColor(37, 99, 235, 30)); // accent (#2563EB) @ 12% alpha
            painter.drawRoundedRect(legendX - 5, legendY, width() - legendX, itemHeight, 4, 4);
        }

        painter.setPen(Qt::NoPen);
        painter.setBrush(slice.color);
        painter.drawRoundedRect(legendX, legendY + (itemHeight - 10) / 2, 10, 10, 2, 2);

        // 缁樺埗鏂囧瓧锛氶珮浜椂鍔犵矖骞跺彉鑹?
        painter.setPen(isHovered ? QColor(nccs::tokens::color::accent) : QColor(nccs::tokens::color::textPrimary));
        font.setBold(isHovered);
        painter.setFont(font);

        double pct = (m_total > 0) ? (100.0 * slice.count / m_total) : 0.0;
        QString text = QString("%1: %2 (%3%)").arg(slice.label).arg(slice.count).arg(pct, 0, 'f', 1);
        painter.drawText(legendX + 18, legendY + itemHeight - 4, text);
        
        // 閲嶇疆瀛椾綋鏍峰紡
        font.setBold(false);
        painter.setFont(font);

        legendY += itemHeight;
    }
}

} // namespace nccs
