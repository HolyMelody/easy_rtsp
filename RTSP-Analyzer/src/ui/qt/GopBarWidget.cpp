// GopBarWidget - GOP timeline visualization bar widget

#include "ui/qt/GopBarWidget.h"

#include "ui/qt/RTSPAnalysisPage.h"

#include <QDateTime>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

namespace nccs {

namespace {
constexpr bool kUseGopGroupView = true;
constexpr int kDragThresholdPx = 6;
constexpr int kHeaderTop = 6;
constexpr int kHeaderHeight = 18;
constexpr int kFrameStripTop = 38;
constexpr int kFrameStripHeight = 64;
constexpr int kGopBandHeight = 16;
constexpr int kFooterHeight = 18;

QColor frameColor(const NALUInfo& nalu)
{
    if (nalu.type == NALUType::IDR) return QColor("#FF3B30");
    if (nalu.type == NALUType::SPS || nalu.type == NALUType::PPS) return QColor("#34C759");
    return QColor("#007AFF");
}

struct GopSpan {
    int start = 0;
    int end = 0;
    int index = 0;
    uint64_t gopIndex = 0;
    uint64_t representativeFrameNo = 0;
    int health = PacketSummary::HEALTHY;
};

QVector<GopSpan> buildGopSpans(const QVector<NALUInfo>& history, RTSPAnalysisPage* page)
{
    QVector<GopSpan> spans;
    if (history.isEmpty()) {
        return spans;
    }

    bool hasExplicitGopIndex = false;
    for (const auto& item : history) {
        if (item.gopIndex > 0) {
            hasExplicitGopIndex = true;
            break;
        }
    }

    int currentStart = 0;
    auto flushSpan = [&](int start, int end) {
        if (start < 0 || end < start || end >= history.size()) {
            return;
        }
        GopSpan span;
        span.start = start;
        span.end = end;
        span.index = spans.size() + 1;
        span.gopIndex = history.at(start).gopIndex > 0 ? history.at(start).gopIndex : static_cast<uint64_t>(span.index);
        span.representativeFrameNo = history.at(start).videoFrameNo;
        span.health = PacketSummary::HEALTHY;

        for (int i = start; i <= end; ++i) {
            const auto& nalu = history.at(i);
            if (page && page->packetManager()) {
                const PacketSummary::Health health = page->packetManager()->getFrameHealthStatus(nalu.videoFrameNo);
                if (health == PacketSummary::CRITICAL) {
                    span.health = PacketSummary::CRITICAL;
                } else if (health == PacketSummary::DAMAGED && span.health == PacketSummary::HEALTHY) {
                    span.health = PacketSummary::DAMAGED;
                }
            }
            if (!nalu.complianceValid && span.health == PacketSummary::HEALTHY) {
                span.health = PacketSummary::DAMAGED;
            }
        }
        spans.push_back(span);
    };

    for (int i = 0; i < history.size(); ++i) {
        bool shouldSplit = false;
        if (hasExplicitGopIndex) {
            const uint64_t currentGopIndex = history.at(i).gopIndex;
            const uint64_t startGopIndex = history.at(currentStart).gopIndex;
            shouldSplit = (i > currentStart && currentGopIndex > 0 && startGopIndex > 0 && currentGopIndex != startGopIndex);
        } else {
            shouldSplit = (i > currentStart && history.at(i).type == NALUType::IDR);
        }
        if (shouldSplit) {
            flushSpan(currentStart, i - 1);
            currentStart = i;
        }
    }
    flushSpan(currentStart, history.size() - 1);
    return spans;
}
} // namespace

GopBarWidget::GopBarWidget(QWidget* parent)
    : QWidget(parent)
{
    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
}

void GopBarWidget::updateData(const QVector<NALUInfo>& history)
{
    m_history = history;
    update();
}

void GopBarWidget::setGroupViewEnabled(bool enabled)
{
    if (m_useGroupView == enabled) {
        return;
    }
    m_useGroupView = enabled;
    m_dragging = false;
    update();
    emit viewModeChanged(m_useGroupView);
}

void GopBarWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.fillRect(rect(), QColor("#F5F5F7"));

    if (m_history.isEmpty()) {
        painter.setPen(QColor("#8E8E93"));
        painter.drawText(rect(), Qt::AlignCenter, "Waiting for GOP data...");
        return;
    }

    if (kUseGopGroupView && m_useGroupView) {
        const QVector<GopSpan> spans = buildGopSpans(m_history, qobject_cast<RTSPAnalysisPage*>(window()));
        if (spans.isEmpty()) {
            painter.setPen(QColor("#8E8E93"));
            painter.drawText(rect(), Qt::AlignCenter, "Waiting for GOP data...");
            return;
        }

        const double widthPx = width();
        const double heightPx = height();
        const int leftMargin = 100;

        const int gopBandHeight = qBound(18, static_cast<int>(heightPx * 0.20), 26);
        const int bandY = 10;
        const int ribbonHeight = qBound(20, static_cast<int>(heightPx * 0.20), 24);
        const int ribbonY = static_cast<int>(heightPx) - ribbonHeight - 5;
        const int mainBarGap = 8;
        const int mainBarY = bandY + gopBandHeight + 6;
        int mainBarHeight = ribbonY - mainBarY - mainBarGap;
        if (mainBarHeight < 24) {
            mainBarHeight = 24;
        }

        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#EBEBED"));
        painter.drawRect(0, 0, leftMargin - 10, static_cast<int>(heightPx));

        painter.setPen(QColor("#4B4B4B"));
        painter.setFont(QFont("Segoe UI", 9, QFont::Bold));
        painter.drawText(QRect(5, mainBarY, leftMargin - 15, mainBarHeight),
            Qt::AlignRight | Qt::AlignVCenter, "GOP density");
        painter.drawText(QRect(5, ribbonY, leftMargin - 15, ribbonHeight),
            Qt::AlignRight | Qt::AlignVCenter, "Frame health");

        qint64 totalBytes = 0;
        for (const auto& nalu : m_history) {
            totalBytes += nalu.size;
        }
        if (totalBytes == 0) {
            return;
        }

        const double drawAreaWidth = widthPx - leftMargin;
        const double effectiveWidth = drawAreaWidth * m_zoomFactor;
        double currentX = widthPx - m_panOffsetPx;

        RTSPAnalysisPage* page = qobject_cast<RTSPAnalysisPage*>(window());
        if (!page) {
            QWidget* parent = parentWidget();
            while (parent) {
                page = qobject_cast<RTSPAnalysisPage*>(parent);
                if (page) {
                    break;
                }
                parent = parent->parentWidget();
            }
        }

        for (const auto& span : spans) {
            int spanStart = span.start;
            int spanEnd = span.end;
            qint64 spanBytes = 0;
            for (int i = spanStart; i <= spanEnd; ++i) {
                spanBytes += m_history.at(i).size;
            }
            const double spanWidth = static_cast<double>(spanBytes) / totalBytes * effectiveWidth;
            currentX -= spanWidth;
            if (currentX + spanWidth <= leftMargin || currentX >= widthPx) {
                continue;
            }

            double drawX = qMax(static_cast<double>(leftMargin), currentX);
            double drawWidth = spanWidth - (drawX - currentX);
            if (drawX + drawWidth > widthPx) {
                drawWidth = widthPx - drawX;
            }
            if (drawWidth <= 0.5) {
                continue;
            }

            const QRectF gopRect(drawX, bandY, drawWidth - 1.0, gopBandHeight);
            const QColor gopColor = span.health == PacketSummary::CRITICAL ? QColor("#DC3545")
                : (span.health == PacketSummary::DAMAGED ? QColor("#FD7E14") : QColor("#28A745"));
            painter.fillRect(gopRect, gopColor);
            painter.setPen(Qt::white);
            painter.setFont(QFont("Segoe UI", 8, QFont::Bold));
            painter.drawText(gopRect.adjusted(4, 0, -4, 0), Qt::AlignVCenter | Qt::AlignLeft,
                             QString("GOP %1").arg(span.gopIndex > 0 ? span.gopIndex : static_cast<uint64_t>(span.index)));
            painter.drawText(gopRect.adjusted(4, 0, -4, 0), Qt::AlignVCenter | Qt::AlignHCenter,
                             QString("#%1").arg(span.representativeFrameNo));
            painter.drawText(gopRect.adjusted(4, 0, -4, 0), Qt::AlignVCenter | Qt::AlignRight,
                             span.health == PacketSummary::CRITICAL ? "FAIL"
                             : (span.health == PacketSummary::DAMAGED ? "WARN" : "OK"));

            double spanCurrentX = currentX + spanWidth;
            const double spanDrawArea = drawWidth;
            const double spanFrameW = spanDrawArea / qMax(1, spanEnd - spanStart + 1);
            double frameX = drawX;
            for (int i = spanStart; i <= spanEnd; ++i) {
                const auto& nalu = m_history.at(i);
                const double blockWidth = static_cast<double>(nalu.size) / qMax<qint64>(1, spanBytes) * spanDrawArea;
                QRectF barRect(frameX, mainBarY, qMax(1.0, blockWidth - 1.0), mainBarHeight);
                QRectF ribbonRect(frameX, ribbonY, qMax(1.0, blockWidth - 1.0), ribbonHeight);

                if (nalu.type == NALUType::IDR) {
                    painter.fillRect(QRectF(frameX - 4, 0, 3, heightPx), QColor("#D2D2D7"));
                    painter.setPen(QColor("#FFFFFF"));
                    painter.drawLine(QPointF(frameX - 1, 0), QPointF(frameX - 1, heightPx));
                }

                QColor baseColor;
                switch (nalu.type) {
                case NALUType::IDR:
                    baseColor = QColor("#FF3B30");
                    break;
                case NALUType::SPS:
                case NALUType::PPS:
                    baseColor = QColor("#34C759");
                    break;
                default:
                    baseColor = QColor("#007AFF");
                    break;
                }

                QLinearGradient grad(frameX, mainBarY, frameX, mainBarY + mainBarHeight);
                grad.setColorAt(0, baseColor.lighter(115));
                grad.setColorAt(0.5, baseColor);
                grad.setColorAt(1, baseColor.darker(110));

                painter.setPen(Qt::NoPen);
                painter.setBrush(grad);
                painter.drawRoundedRect(barRect, 2, 2);
                painter.fillRect(ribbonRect, QColor("#F2F2F7"));

                if (page && page->packetManager()) {
                    const qint64 now = QDateTime::currentMSecsSinceEpoch();
                    const bool backendConnected = page->m_probeClient && page->m_probeClient->isConnected();
                    const bool dataTimeout = page->m_useBackendTruth && backendConnected
                        && (page->m_lastBackendDataTime > 0)
                        && ((now - page->m_lastBackendDataTime) > 3000);

                    PacketSummary::Health frameHealth = page->packetManager()->getFrameHealthStatus(nalu.videoFrameNo);
                    int frameLoss = static_cast<int>(page->packetManager()->getFrameLossCount(nalu.videoFrameNo));
                    const QVector<int> legacyHealth = page->packetManager()->getFrameHealthMap(nalu.videoFrameNo);
                    int probeLoss = 0;
                    for (int status : legacyHealth) {
                        if (status == 1) {
                            ++probeLoss;
                        }
                    }
                    if (probeLoss > 0 && frameHealth == PacketSummary::HEALTHY) {
                        frameHealth = (nalu.type == NALUType::IDR)
                            ? PacketSummary::CRITICAL
                            : PacketSummary::DAMAGED;
                    }
                    if (probeLoss > 0) {
                        frameLoss = qMax(frameLoss, probeLoss);
                    }

                    if (frameHealth == PacketSummary::CRITICAL || dataTimeout) {
                        painter.fillRect(ribbonRect, QColor("#DC3545"));
                        painter.setBrush(QColor("#DC3545"));
                        QPolygonF tri;
                        tri << QPointF(frameX + blockWidth / 2, ribbonY - 6)
                            << QPointF(frameX + blockWidth / 2 - 5, ribbonY)
                            << QPointF(frameX + blockWidth / 2 + 5, ribbonY);
                        painter.drawPolygon(tri);
                        if (blockWidth > 35) {
                            painter.setPen(Qt::white);
                            painter.setFont(QFont("Segoe UI", 8, QFont::Bold));
                            painter.drawText(ribbonRect, Qt::AlignCenter,
                                dataTimeout ? "TIMEOUT" : QString("L:%1").arg(frameLoss));
                        }
                    } else if (frameHealth == PacketSummary::DAMAGED) {
                        painter.fillRect(ribbonRect, QColor("#FD7E14"));
                        painter.setBrush(QColor("#FD7E14"));
                        QPolygonF tri;
                        tri << QPointF(frameX + blockWidth / 2, ribbonY - 6)
                            << QPointF(frameX + blockWidth / 2 - 5, ribbonY)
                            << QPointF(frameX + blockWidth / 2 + 5, ribbonY);
                        painter.drawPolygon(tri);
                        if (blockWidth > 50) {
                            painter.setPen(Qt::white);
                            painter.setFont(QFont("Segoe UI", 7, QFont::Bold));
                            painter.drawText(ribbonRect, Qt::AlignCenter,
                                frameLoss > 0 ? QString("L:%1").arg(frameLoss) : "DAMAGED");
                        } else if (blockWidth > 25) {
                            painter.setPen(Qt::white);
                            painter.setFont(QFont("Segoe UI", 7, QFont::Bold));
                            painter.drawText(ribbonRect, Qt::AlignCenter, "D!");
                        }
                    } else {
                        const QColor greenColor = (nalu.type == NALUType::IDR)
                            ? QColor("#28A745")
                            : QColor("#94D3A2");
                        painter.fillRect(ribbonRect, greenColor);
                        if (blockWidth > 25) {
                            painter.setPen(Qt::white);
                            painter.setFont(QFont("Segoe UI", 7, QFont::Bold));
                            painter.drawText(ribbonRect, Qt::AlignCenter, "OK");
                        }
                    }
                }

                if (blockWidth > 20) {
                    painter.setPen(Qt::white);
                    painter.setFont(QFont("Segoe UI", 8, QFont::Bold));
                    painter.drawText(barRect, Qt::AlignCenter, nalu.type == NALUType::IDR ? "I" : "P");
                }
                frameX += blockWidth;
            }
        }

        painter.setPen(QColor("#334155"));
        painter.setFont(QFont("Segoe UI", 10, QFont::DemiBold));
        painter.drawText(QRect(0, 0, width(), kHeaderHeight),
                         Qt::AlignLeft | Qt::AlignTop,
                         "Frame strip with GOP bands");
        return;
    }

    if (!kUseGopGroupView || !m_useGroupView) {
        const double widthPx = width();
        const double heightPx = height();
        const int leftMargin = 100;

        const int ribbonHeight = qBound(20, static_cast<int>(heightPx * 0.25), 25);
        const int ribbonY = static_cast<int>(heightPx) - ribbonHeight - 5;
        const int mainBarGap = 8;
        const int mainBarY = 10;
        int mainBarHeight = ribbonY - mainBarY - mainBarGap;
        if (mainBarHeight < 20) {
            mainBarHeight = 20;
        }

        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#EBEBED"));
        painter.drawRect(0, 0, leftMargin - 10, static_cast<int>(heightPx));

        painter.setPen(QColor("#4B4B4B"));
        painter.setFont(QFont("Segoe UI", 9, QFont::Bold));
        painter.drawText(QRect(5, mainBarY, leftMargin - 15, mainBarHeight),
            Qt::AlignRight | Qt::AlignVCenter, "GOP density");
        painter.drawText(QRect(5, ribbonY, leftMargin - 15, ribbonHeight),
            Qt::AlignRight | Qt::AlignVCenter, "Frame health");

        qint64 totalBytes = 0;
        for (const auto& nalu : m_history) {
            totalBytes += nalu.size;
        }
        if (totalBytes == 0) {
            return;
        }

        const double drawAreaWidth = widthPx - leftMargin;
        const double effectiveWidth = drawAreaWidth * m_zoomFactor;
        double currentX = widthPx - m_panOffsetPx;

        RTSPAnalysisPage* page = qobject_cast<RTSPAnalysisPage*>(window());
        if (!page) {
            QWidget* parent = parentWidget();
            while (parent) {
                page = qobject_cast<RTSPAnalysisPage*>(parent);
                if (page) {
                    break;
                }
                parent = parent->parentWidget();
            }
        }

        for (int i = m_history.size() - 1; i >= 0; --i) {
            const auto& nalu = m_history[i];
            const double blockWidth = static_cast<double>(nalu.size) / totalBytes * effectiveWidth;
            currentX -= blockWidth;

            if (currentX + blockWidth <= leftMargin || currentX >= widthPx) {
                continue;
            }

            double drawX = qMax(static_cast<double>(leftMargin), currentX);
            double drawWidth = blockWidth - (drawX - currentX);
            if (drawX + drawWidth > widthPx) {
                drawWidth = widthPx - drawX;
            }
            if (drawWidth <= 0.5) {
                continue;
            }

            if (nalu.type == NALUType::IDR) {
                painter.fillRect(QRectF(drawX - 4, 0, 3, heightPx), QColor("#D2D2D7"));
                painter.setPen(QColor("#FFFFFF"));
                painter.drawLine(QPointF(drawX - 1, 0), QPointF(drawX - 1, heightPx));
            }

            QColor baseColor;
            switch (nalu.type) {
            case NALUType::IDR:
                baseColor = QColor("#FF3B30");
                break;
            case NALUType::SPS:
            case NALUType::PPS:
                baseColor = QColor("#34C759");
                break;
            default:
                baseColor = QColor("#007AFF");
                break;
            }

            QLinearGradient grad(drawX, mainBarY, drawX, mainBarY + mainBarHeight);
            grad.setColorAt(0, baseColor.lighter(115));
            grad.setColorAt(0.5, baseColor);
            grad.setColorAt(1, baseColor.darker(110));

            QRectF barRect(drawX, mainBarY, drawWidth - 1.0, mainBarHeight);
            painter.setPen(Qt::NoPen);
            painter.setBrush(grad);
            painter.drawRoundedRect(barRect, 2, 2);

            QRectF ribbonRect(drawX, ribbonY, drawWidth - 1.0, ribbonHeight);
            painter.fillRect(ribbonRect, QColor("#F2F2F7"));

            if (page && page->packetManager()) {
                const qint64 now = QDateTime::currentMSecsSinceEpoch();
                const bool backendConnected = page->m_probeClient && page->m_probeClient->isConnected();
                const bool dataTimeout = page->m_useBackendTruth && backendConnected
                    && (page->m_lastBackendDataTime > 0)
                    && ((now - page->m_lastBackendDataTime) > 3000);

                PacketSummary::Health frameHealth = page->packetManager()->getFrameHealthStatus(nalu.videoFrameNo);
                int frameLoss = static_cast<int>(page->packetManager()->getFrameLossCount(nalu.videoFrameNo));

                const QVector<int> legacyHealth = page->packetManager()->getFrameHealthMap(nalu.videoFrameNo);
                int probeLoss = 0;
                for (int status : legacyHealth) {
                    if (status == 1) {
                        ++probeLoss;
                    }
                }

                if (probeLoss > 0 && frameHealth == PacketSummary::HEALTHY) {
                    frameHealth = (nalu.type == NALUType::IDR)
                        ? PacketSummary::CRITICAL
                        : PacketSummary::DAMAGED;
                }
                if (probeLoss > 0) {
                    frameLoss = qMax(frameLoss, probeLoss);
                }

                if (frameHealth == PacketSummary::CRITICAL || dataTimeout) {
                    painter.fillRect(ribbonRect, QColor("#DC3545"));
                    painter.setBrush(QColor("#DC3545"));
                    QPolygonF tri;
                    tri << QPointF(drawX + drawWidth / 2, ribbonY - 6)
                        << QPointF(drawX + drawWidth / 2 - 5, ribbonY)
                        << QPointF(drawX + drawWidth / 2 + 5, ribbonY);
                    painter.drawPolygon(tri);

                    if (drawWidth > 35) {
                        painter.setPen(Qt::white);
                        painter.setFont(QFont("Segoe UI", 8, QFont::Bold));
                        painter.drawText(ribbonRect, Qt::AlignCenter,
                            dataTimeout ? "TIMEOUT" : QString("L:%1").arg(frameLoss));
                    }
                } else if (frameHealth == PacketSummary::DAMAGED) {
                    painter.fillRect(ribbonRect, QColor("#FD7E14"));
                    painter.setBrush(QColor("#FD7E14"));

                    QPolygonF tri;
                    tri << QPointF(drawX + drawWidth / 2, ribbonY - 6)
                        << QPointF(drawX + drawWidth / 2 - 5, ribbonY)
                        << QPointF(drawX + drawWidth / 2 + 5, ribbonY);
                    painter.drawPolygon(tri);

                    if (drawWidth > 50) {
                        painter.setPen(Qt::white);
                        painter.setFont(QFont("Segoe UI", 7, QFont::Bold));
                        painter.drawText(ribbonRect, Qt::AlignCenter,
                            frameLoss > 0 ? QString("L:%1").arg(frameLoss) : "DAMAGED");
                    } else if (drawWidth > 25) {
                        painter.setPen(Qt::white);
                        painter.setFont(QFont("Segoe UI", 7, QFont::Bold));
                        painter.drawText(ribbonRect, Qt::AlignCenter, "D!");
                    }
                } else {
                    const QColor greenColor = (nalu.type == NALUType::IDR)
                        ? QColor("#28A745")
                        : QColor("#94D3A2");
                    painter.fillRect(ribbonRect, greenColor);

                    if (drawWidth > 25) {
                        painter.setPen(Qt::white);
                        painter.setFont(QFont("Segoe UI", 7, QFont::Bold));
                        painter.drawText(ribbonRect, Qt::AlignCenter, "OK");
                    }
                }
            }

            if (drawWidth > 20) {
                painter.setPen(Qt::white);
                painter.setFont(QFont("Segoe UI", 8, QFont::Bold));
                painter.drawText(barRect, Qt::AlignCenter, nalu.type == NALUType::IDR ? "I" : "P");
            }
        }
        return;
    }

    painter.setPen(QColor("#334155"));
    painter.setFont(QFont("Segoe UI", 10, QFont::DemiBold));
    painter.drawText(QRect(0, 0, width(), kHeaderHeight),
                     Qt::AlignLeft | Qt::AlignTop,
                     "Frame strip with GOP bands");
}

void GopBarWidget::wheelEvent(QWheelEvent* event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        setGroupViewEnabled(!m_useGroupView);
        event->accept();
        return;
    }

    if (event->angleDelta().y() > 0) {
        m_zoomFactor *= 1.2;
    } else {
        m_zoomFactor /= 1.2;
    }
    m_zoomFactor = qBound(0.2, m_zoomFactor, 10.0);
    update();
}

void GopBarWidget::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        return;
    }
    m_dragging = true;
    m_lastMousePos = event->pos();
}

void GopBarWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (m_dragging) {
        const int deltaX = event->pos().x() - m_lastMousePos.x();
        m_panOffsetPx -= deltaX;
        m_lastMousePos = event->pos();
        update();
    }
}

void GopBarWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        return;
    }

    m_dragging = false;
}

} // namespace nccs
