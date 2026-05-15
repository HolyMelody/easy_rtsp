// GopBarWidget - GOP timeline visualization bar widget

#include "ui/qt/GopBarWidget.h"

#include "ui/qt/RTSPAnalysisPage.h"

#include <QDateTime>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

namespace nccs {

void GopBarWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    if (m_history.isEmpty()) {
        painter.fillRect(rect(), QColor("#F5F5F7"));
        painter.setPen(QColor("#8E8E93"));
        painter.drawText(rect(), Qt::AlignCenter, "Waiting for GOP data...");
        return;
    }

    painter.fillRect(rect(), QColor("#F5F5F7"));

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
}

void GopBarWidget::wheelEvent(QWheelEvent* event)
{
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
    if (event->button() == Qt::LeftButton) {
        m_dragging = true;
        m_lastMousePos = event->pos();
    }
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
    if (event->button() == Qt::LeftButton) {
        m_dragging = false;
    }
}

} // namespace nccs
