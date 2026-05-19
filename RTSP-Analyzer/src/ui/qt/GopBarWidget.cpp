// GopBarWidget - GOP timeline visualization bar widget

#include "ui/qt/GopBarWidget.h"

#include "ui/qt/RTSPAnalysisPage.h"

#include <algorithm>

#include <QDateTime>
#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>

namespace nccs {

namespace {
constexpr bool kUseGopGroupView = true;
constexpr int kDragThresholdPx = 6;
constexpr double kMinCardWidth = 220.0;
constexpr double kMaxCardWidth = 340.0;
constexpr double kMinCardStep = 200.0;
constexpr double kMinZoom = 0.65;
constexpr double kMaxZoom = 6.0;
constexpr double kFrameLabelZoomThreshold = 2.2;
constexpr double kFrameIEmphasisZoomThreshold = 1.7;

QColor frameColor(const NALUInfo& nalu)
{
    if (nalu.type == NALUType::IDR) return QColor("#FF3B30");
    if (nalu.type == NALUType::SPS || nalu.type == NALUType::PPS) return QColor("#34C759");
    return QColor("#007AFF");
}

QString frameLabel(const NALUInfo& nalu)
{
    switch (nalu.type) {
    case NALUType::IDR: return "I";
    case NALUType::P_Slice:
    case NALUType::Slice: return "P";
    case NALUType::B_Slice: return "B";
    case NALUType::SPS: return "SPS";
    case NALUType::PPS: return "PPS";
    case NALUType::VPS: return "VPS";
    case NALUType::SEI: return "SEI";
    default: return "?";
    }
}

QString healthLabel(PacketSummary::Health health, bool dataTimeout)
{
    if (dataTimeout) {
        return "TIMEOUT";
    }
    if (health == PacketSummary::CRITICAL) {
        return "CRITICAL";
    }
    if (health == PacketSummary::DAMAGED) {
        return "DAMAGED";
    }
    return "OK";
}

struct GopSpan {
    int start = 0;
    int end = 0;
    uint64_t gopIndex = 0;
    uint64_t representativeFrameNo = 0;
    qint64 startTimestampMs = 0;
    qint64 durationMs = 0;
    int frameCount = 0;
    int idrCount = 0;
    int pCount = 0;
    int bCount = 0;
    int spsCount = 0;
    int ppsCount = 0;
    int vpsCount = 0;
    int seiCount = 0;
    int invalidCount = 0;
    int lossCount = 0;
    PacketSummary::Health health = PacketSummary::HEALTHY;
};

QString gopStageLabel(const GopSpan& span, int historySize)
{
    if (historySize > 0 && span.end == historySize - 1) {
        return "LIVE";
    }
    return "DONE";
}

static RTSPAnalysisPage* resolvePage(QWidget* widget)
{
    if (!widget) {
        return nullptr;
    }
    if (auto* page = qobject_cast<RTSPAnalysisPage*>(widget)) {
        return page;
    }
    QWidget* parent = widget->parentWidget();
    while (parent) {
        if (auto* page = qobject_cast<RTSPAnalysisPage*>(parent)) {
            return page;
        }
        parent = parent->parentWidget();
    }
    return nullptr;
}

static uint64_t normalizeGopIndex(const NALUInfo& nalu, uint64_t fallbackIndex)
{
    return nalu.gopIndex > 0 ? nalu.gopIndex : fallbackIndex;
}

static QVector<GopSpan> buildGopSpans(const QVector<NALUInfo>& history, RTSPAnalysisPage* page)
{
    QVector<GopSpan> spans;
    if (history.isEmpty()) {
        return spans;
    }

    const bool hasExplicitGopIndex = std::any_of(history.begin(), history.end(), [](const NALUInfo& nalu) {
        return nalu.gopIndex > 0;
    });

    auto accumulateFrame = [page](GopSpan& span, const NALUInfo& nalu) {
        ++span.frameCount;
        switch (nalu.type) {
        case NALUType::IDR: ++span.idrCount; break;
        case NALUType::P_Slice:
        case NALUType::Slice: ++span.pCount; break;
        case NALUType::B_Slice: ++span.bCount; break;
        case NALUType::SPS: ++span.spsCount; break;
        case NALUType::PPS: ++span.ppsCount; break;
        case NALUType::VPS: ++span.vpsCount; break;
        case NALUType::SEI: ++span.seiCount; break;
        default: break;
        }

        if (!nalu.complianceValid) {
            ++span.invalidCount;
        }

        if (page && page->packetManager() && nalu.videoFrameNo > 0) {
            span.lossCount = qMax(span.lossCount, static_cast<int>(page->packetManager()->getFrameLossCount(nalu.videoFrameNo)));
            const PacketSummary::Health frameHealth = page->packetManager()->getFrameHealthStatus(nalu.videoFrameNo);
            if (frameHealth == PacketSummary::CRITICAL) {
                span.health = PacketSummary::CRITICAL;
            } else if (frameHealth == PacketSummary::DAMAGED && span.health == PacketSummary::HEALTHY) {
                span.health = PacketSummary::DAMAGED;
            }
        }
    };

    auto finalize = [&](int start, int end, uint64_t fallbackIndex) {
        if (start < 0 || end < start || end >= history.size()) {
            return;
        }
        GopSpan span;
        span.start = start;
        span.end = end;
        span.gopIndex = normalizeGopIndex(history.at(start), fallbackIndex);
        span.startTimestampMs = history.at(start).timestampMs;
        span.durationMs = qMax<qint64>(0, history.at(end).timestampMs - history.at(start).timestampMs);
        span.representativeFrameNo = history.at(start).videoFrameNo;
        span.health = PacketSummary::HEALTHY;

        for (int i = start; i <= end; ++i) {
            const auto& nalu = history.at(i);
            if (span.representativeFrameNo == 0 || nalu.type == NALUType::IDR) {
                span.representativeFrameNo = nalu.videoFrameNo;
            }
            accumulateFrame(span, nalu);
        }

        if (span.health == PacketSummary::HEALTHY && (span.lossCount > 0 || span.invalidCount > 0)) {
            span.health = (span.idrCount > 0 || span.frameCount > 0) ? PacketSummary::DAMAGED : PacketSummary::DAMAGED;
        }
        if (span.representativeFrameNo == 0) {
            span.representativeFrameNo = history.at(start).videoFrameNo;
        }
        spans.push_back(span);
    };

    if (hasExplicitGopIndex) {
        int start = -1;
        uint64_t activeIndex = 0;
        for (int i = 0; i < history.size(); ++i) {
            const uint64_t currentIndex = history.at(i).gopIndex;
            if (currentIndex == 0) {
                if (start >= 0 && i == history.size() - 1) {
                    finalize(start, i, activeIndex);
                }
                continue;
            }
            if (start < 0) {
                start = i;
                activeIndex = currentIndex;
                continue;
            }
            if (currentIndex != activeIndex) {
                finalize(start, i - 1, activeIndex);
                start = i;
                activeIndex = currentIndex;
            }
        }
        if (start >= 0) {
            finalize(start, history.size() - 1, activeIndex);
        }
        return spans;
    }

    int firstIdr = -1;
    for (int i = 0; i < history.size(); ++i) {
        if (history.at(i).type == NALUType::IDR) {
            firstIdr = i;
            break;
        }
    }

    if (firstIdr < 0) {
        return spans;
    }

    uint64_t fallbackIndex = 1;
    int start = firstIdr;
    for (int i = firstIdr + 1; i < history.size(); ++i) {
        if (history.at(i).type == NALUType::IDR) {
            finalize(start, i - 1, fallbackIndex++);
            start = i;
        }
    }
    finalize(start, history.size() - 1, fallbackIndex);
    return spans;
}

static void paintFrameHealthRibbon(QPainter& painter,
                                   const QRectF& ribbonRect,
                                   const QRectF& triangleRect,
                                   const NALUInfo& nalu,
                                   const PacketSummary::Health frameHealth,
                                   const bool dataTimeout,
                                   const int frameLoss,
                                   const double blockWidth)
{
    if (frameHealth == PacketSummary::CRITICAL || dataTimeout) {
        painter.fillRect(ribbonRect, QColor("#DC3545"));
        painter.setBrush(QColor("#DC3545"));
        QPolygonF tri;
        tri << QPointF(triangleRect.center().x(), triangleRect.top() - 6)
            << QPointF(triangleRect.left(), triangleRect.top())
            << QPointF(triangleRect.right(), triangleRect.top());
        painter.drawPolygon(tri);
        if (blockWidth > 35) {
            painter.setPen(Qt::white);
            painter.setFont(QFont("Segoe UI", 8, QFont::Bold));
            painter.drawText(ribbonRect, Qt::AlignCenter,
                dataTimeout ? "TIMEOUT" : QString("L:%1").arg(frameLoss));
        }
        return;
    }

    if (frameHealth == PacketSummary::DAMAGED) {
        painter.fillRect(ribbonRect, QColor("#FD7E14"));
        painter.setBrush(QColor("#FD7E14"));
        QPolygonF tri;
        tri << QPointF(triangleRect.center().x(), triangleRect.top() - 6)
            << QPointF(triangleRect.left(), triangleRect.top())
            << QPointF(triangleRect.right(), triangleRect.top());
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
        return;
    }

    const QColor greenColor = (nalu.type == NALUType::IDR) ? QColor("#28A745") : QColor("#94D3A2");
    painter.fillRect(ribbonRect, greenColor);
    if (blockWidth > 25) {
        painter.setPen(Qt::white);
        painter.setFont(QFont("Segoe UI", 7, QFont::Bold));
        painter.drawText(ribbonRect, Qt::AlignCenter, "OK");
    }
}
} // namespace

GopBarWidget::GopBarWidget(QWidget* parent)
    : QWidget(parent)
{
    setBackgroundRole(QPalette::Base);
    setAutoFillBackground(true);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    m_panAnimationTimer.setInterval(16);
    connect(&m_panAnimationTimer, &QTimer::timeout, this, &GopBarWidget::advancePanAnimation);
}

void GopBarWidget::updateData(const QVector<NALUInfo>& history, const QVector<GopSummaryItem>& gops)
{
    m_history = history;
    m_gops = gops;
    if (m_useGroupView) {
        const QRect contentRect = rect().adjusted(10, 12, -10, -10);
        const int leftMargin = 88;
        const int cardGap = 16;
        const double drawAreaWidth = qMax(1.0, static_cast<double>(contentRect.width() - leftMargin - 12));
        const double cardWidth = qBound(kMinCardWidth, drawAreaWidth * 0.44, kMaxCardWidth);
        const double totalStreamWidth = qMax(0.0, m_gops.size() * cardWidth + qMax(0, m_gops.size() - 1) * cardGap - cardGap);
        const double targetPan = qMax(0.0, totalStreamWidth - drawAreaWidth);
        if (m_followLiveEdge) {
            m_panOffsetPx = targetPan;
            m_displayPanOffsetPx = targetPan;
            m_panAnimationTimer.start();
        } else {
            clampPanToContent();
            if (!m_dragging) {
                m_panAnimationTimer.stop();
            }
        }
    } else {
        m_panAnimationTimer.stop();
    }
    update();
}

void GopBarWidget::setGroupViewEnabled(bool enabled)
{
    if (m_useGroupView == enabled) {
        return;
    }
    m_useGroupView = enabled;
    m_dragging = false;
    if (m_useGroupView) {
        m_followLiveEdge = true;
        m_panAnimationTimer.start();
        clampPanToContent();
    } else {
        m_followLiveEdge = true;
        m_panAnimationTimer.stop();
        m_panOffsetPx = 0.0;
        m_zoomFactor = 1.0;
        m_displayPanOffsetPx = m_panOffsetPx;
    }
    update();
    emit viewModeChanged(m_useGroupView);
}

void GopBarWidget::setFollowLiveEdge(bool enabled)
{
    if (m_followLiveEdge == enabled) {
        return;
    }
    m_followLiveEdge = enabled;
    if (!m_followLiveEdge) {
        m_panAnimationTimer.stop();
    }
    if (m_followLiveEdge && m_useGroupView) {
        clampPanToContent();
        m_displayPanOffsetPx = m_panOffsetPx;
        m_panAnimationTimer.start();
    }
    emit followLiveEdgeChanged(m_followLiveEdge);
    update();
}

void GopBarWidget::paintGopView(QPainter& painter)
{
    m_gopCardRects.clear();

    const QRect contentRect = rect().adjusted(10, 12, -10, -10);
    const int leftMargin = 88;
    const int ribbonHeight = 18;
    const int titleHeight = 18;
    const int bodyTop = contentRect.top() + titleHeight + 4;
    const int cardTop = bodyTop;
    const int cardHeight = qMax(84, contentRect.height() - titleHeight - 8);
    const int cardGap = 10;

    painter.setPen(QColor("#334155"));
    painter.setFont(QFont("Segoe UI", 10, QFont::DemiBold));
    painter.drawText(QRect(contentRect.left(), contentRect.top(), contentRect.width(), titleHeight),
                     Qt::AlignLeft | Qt::AlignTop,
                     "GOP stream");

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#EBEBED"));
    painter.drawRect(QRect(contentRect.left(), bodyTop - 2, leftMargin - 12, cardHeight));
    painter.setPen(QColor("#4B4B4B"));
    painter.setFont(QFont("Segoe UI", 9, QFont::Bold));
    painter.drawText(QRect(contentRect.left() + 6, cardTop + 4, leftMargin - 18, cardHeight - 8),
        Qt::AlignRight | Qt::AlignTop, "GOP");
    painter.drawText(QRect(contentRect.left() + 6, cardTop + cardHeight - ribbonHeight - 8, leftMargin - 18, ribbonHeight),
        Qt::AlignRight | Qt::AlignVCenter, "health");

    RTSPAnalysisPage* page = resolvePage(this);
    const QVector<GopSpan> spans = buildGopSpans(m_history, page);
    if (spans.isEmpty()) {
        painter.setPen(QColor("#8E8E93"));
        painter.setFont(QFont("Segoe UI", 10));
        painter.drawText(QRect(contentRect.left() + leftMargin, bodyTop,
                               contentRect.width() - leftMargin, cardHeight),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         "Waiting for first IDR...");
        return;
    }

    const double drawAreaWidth = contentRect.width() - leftMargin - 12;
    const double cardWidth = qBound(kMinCardWidth, drawAreaWidth * 0.40, kMaxCardWidth);
    const double effectiveStep = qMax(cardWidth * m_zoomFactor, kMinCardStep);
    const double animatedPan = m_displayPanOffsetPx;
    const double minVisibleX = contentRect.left() + leftMargin;
    double currentX = minVisibleX - animatedPan;

    for (const auto& span : spans) {
        const double drawWidth = effectiveStep - 1.0;
        const QRectF cardRect(currentX, cardTop, drawWidth, cardHeight);
        currentX += effectiveStep + cardGap;

        m_gopCardRects.push_back(cardRect);
        if (cardRect.right() < contentRect.left() + leftMargin || cardRect.left() > contentRect.right()) {
            continue;
        }

        const QColor fill = span.health == PacketSummary::CRITICAL ? QColor("#DC3545")
            : (span.health == PacketSummary::DAMAGED ? QColor("#FD7E14") : QColor("#28A745"));
        const QColor accent = fill.lighter(140);
        const QColor trail = QColor(fill.red(), fill.green(), fill.blue(), 90);

        painter.setPen(Qt::NoPen);
        painter.setBrush(fill.lighter(112));
        painter.drawRoundedRect(cardRect, 12, 12);

        painter.setPen(accent.darker(130));
        painter.drawRoundedRect(cardRect.adjusted(1, 1, -1, -1), 11, 11);

        const QRectF trailRect(cardRect.left() - 10, cardRect.center().y() - 3, 18, 6);
        painter.setBrush(trail);
        painter.drawRoundedRect(trailRect, 3, 3);

        const QString stageLabel = gopStageLabel(span, m_history.size());

        const QRectF titleRect = cardRect.adjusted(14, 12, -14, -12);
        painter.setPen(Qt::white);
        painter.setFont(QFont("Segoe UI", 11, QFont::Bold));
        painter.drawText(titleRect, Qt::AlignLeft | Qt::AlignTop,
                         QString("GOP #%1").arg(span.gopIndex));
        painter.setFont(QFont("Segoe UI", 10, QFont::DemiBold));
        painter.drawText(titleRect, Qt::AlignRight | Qt::AlignTop,
                         stageLabel);

        painter.setFont(QFont("Segoe UI", 8));
        painter.drawText(cardRect.adjusted(14, 34, -14, -12), Qt::AlignLeft | Qt::AlignTop,
                         QString("Frames %1 | %2 ms")
                             .arg(span.frameCount)
                             .arg(span.durationMs));
        painter.drawText(cardRect.adjusted(14, 50, -14, -12), Qt::AlignLeft | Qt::AlignTop,
                         QString("I %1  P %2  B %3")
                             .arg(span.idrCount)
                             .arg(span.pCount)
                             .arg(span.bCount));
        painter.drawText(cardRect.adjusted(14, 66, -14, -12), Qt::AlignLeft | Qt::AlignTop,
                         QString("SPS %1  PPS %2  VPS %3  SEI %4")
                             .arg(span.spsCount)
                             .arg(span.ppsCount)
                             .arg(span.vpsCount)
                             .arg(span.seiCount));
        painter.drawText(cardRect.adjusted(14, 82, -14, -12), Qt::AlignLeft | Qt::AlignTop,
                         QString("Representative frame #%1 | Loss %2 | Invalid %3")
                             .arg(span.representativeFrameNo)
                             .arg(span.lossCount)
                             .arg(span.invalidCount));

        const QRectF ribbonRect(cardRect.left() + 1, cardRect.bottom() - ribbonHeight - 12, cardRect.width() - 2, ribbonHeight);
        painter.fillRect(ribbonRect, QColor("#1F2937"));
        painter.setPen(Qt::white);
        painter.setFont(QFont("Segoe UI", 8, QFont::Bold));
        painter.drawText(ribbonRect, Qt::AlignCenter,
                         QString("%1 | Representative frame #%2").arg(stageLabel).arg(span.representativeFrameNo));
    }
}

void GopBarWidget::paintFrameView(QPainter& painter)
{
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
        Qt::AlignRight | Qt::AlignVCenter, "Frame");
    painter.drawText(QRect(5, ribbonY, leftMargin - 15, ribbonHeight),
        Qt::AlignRight | Qt::AlignVCenter, "OK");

    qint64 totalBytes = 0;
    for (const auto& nalu : m_history) {
        totalBytes += qMax(1, nalu.size);
    }
    if (totalBytes == 0) {
        return;
    }

    const double drawAreaWidth = widthPx - leftMargin;
    const double effectiveWidth = drawAreaWidth * m_zoomFactor;
    double currentX = widthPx - m_panOffsetPx;

    RTSPAnalysisPage* page = resolvePage(this);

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

        const QColor baseColor = frameColor(nalu);
        QLinearGradient grad(drawX, mainBarY, drawX, mainBarY + mainBarHeight);
        grad.setColorAt(0, baseColor.lighter(115));
        grad.setColorAt(0.5, baseColor);
        grad.setColorAt(1, baseColor.darker(110));

        const QRectF barRect(drawX, mainBarY, drawWidth - 1.0, mainBarHeight);
        painter.setPen(Qt::NoPen);
        painter.setBrush(grad);
        painter.drawRoundedRect(barRect, 2, 2);

        const QRectF ribbonRect(drawX, ribbonY, drawWidth - 1.0, ribbonHeight);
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

            paintFrameHealthRibbon(painter,
                                   ribbonRect,
                                   QRectF(drawX + drawWidth / 2, ribbonY, drawWidth / 2, ribbonHeight),
                                   nalu,
                                   frameHealth,
                                   dataTimeout,
                                   frameLoss,
                                   drawWidth);
        }

        if (drawWidth > 20) {
            painter.setPen(Qt::white);
            const int labelWeight = (nalu.type == NALUType::IDR && m_zoomFactor >= kFrameIEmphasisZoomThreshold)
                ? QFont::Black
                : QFont::Bold;
            painter.setFont(QFont("Segoe UI", nalu.type == NALUType::IDR ? 9 : 8, labelWeight));
            painter.drawText(barRect, Qt::AlignCenter, frameLabel(nalu));
        }

        if (drawWidth > 42 || (nalu.type == NALUType::IDR && m_zoomFactor >= kFrameLabelZoomThreshold)) {
            painter.setPen(nalu.type == NALUType::IDR ? QColor("#7F1D1D") : QColor("#334155"));
            painter.setFont(QFont("Segoe UI", nalu.type == NALUType::IDR ? 8 : 7, QFont::Bold));
            painter.drawText(barRect.adjusted(6, 2, -6, -4), Qt::AlignTop | Qt::AlignRight,
                             QString("#%1").arg(nalu.videoFrameNo));
        }

        if (nalu.type == NALUType::IDR && drawWidth > 30) {
            painter.setPen(QColor("#FFFFFF"));
            painter.setFont(QFont("Segoe UI", 7, QFont::DemiBold));
            painter.drawText(barRect.adjusted(0, 2, 0, -2), Qt::AlignTop | Qt::AlignHCenter, "IDR");
        }
    }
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
        paintGopView(painter);
        return;
    }

    paintFrameView(painter);
}

void GopBarWidget::wheelEvent(QWheelEvent* event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        setGroupViewEnabled(!m_useGroupView);
        event->accept();
        return;
    }

    const QPointF cursorPos = event->position();
    const QRect contentRect = rect().adjusted(10, 12, -10, -10);
    const int leftMargin = 88;
    const double contentLeft = contentRect.left() + leftMargin;
    const double contentWidth = qMax(1.0, static_cast<double>(contentRect.width() - leftMargin - 12));
    const double cursorContentX = cursorPos.x() - contentLeft;
    if (m_useGroupView && (event->angleDelta().x() != 0 || (event->modifiers() & Qt::ShiftModifier))) {
        m_followLiveEdge = false;
        m_panAnimationTimer.stop();
        emit followLiveEdgeChanged(false);
        const double deltaPx = (event->angleDelta().x() != 0)
            ? -event->angleDelta().x()
            : -event->angleDelta().y();
        m_panOffsetPx += deltaPx * 0.8;
        clampPanToContent();
        m_displayPanOffsetPx = m_panOffsetPx;
        update();
        event->accept();
        return;
    }

    const double oldZoom = m_zoomFactor;
    if (event->angleDelta().y() > 0) {
        m_zoomFactor *= 1.12;
    } else {
        m_zoomFactor /= 1.12;
    }
    m_zoomFactor = qBound(kMinZoom, m_zoomFactor, kMaxZoom);

    if (m_useGroupView) {
        m_followLiveEdge = false;
        m_panAnimationTimer.stop();
        emit followLiveEdgeChanged(false);
        const double streamPoint = (cursorContentX + m_panOffsetPx) / qMax(0.01, oldZoom);
        m_panOffsetPx = streamPoint * m_zoomFactor - cursorContentX;
        clampPanToContent();
        m_displayPanOffsetPx = m_panOffsetPx;
    }
    update();
}

void GopBarWidget::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        return;
    }

    m_dragging = false;
    m_pressOnGopCard = false;
    m_pressedGopIndex = -1;

    if (m_useGroupView) {
        const int index = gopIndexAtPos(event->pos());
        if (index >= 0 && index < m_gops.size()) {
            m_pressOnGopCard = true;
            m_pressedGopIndex = index;
        }
    }

    m_lastMousePos = event->pos();
}

int GopBarWidget::gopIndexAtPos(const QPoint& pos) const
{
    for (int i = 0; i < m_gopCardRects.size() && i < m_gops.size(); ++i) {
        if (m_gopCardRects.at(i).contains(pos)) {
            return i;
        }
    }
    return -1;
}

void GopBarWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (event->buttons() & Qt::LeftButton) {
        const int deltaX = event->pos().x() - m_lastMousePos.x();
        if (!m_dragging && qAbs(deltaX) >= kDragThresholdPx) {
            m_dragging = true;
            m_pressOnGopCard = false;
            m_pressedGopIndex = -1;
            m_followLiveEdge = false;
            m_panAnimationTimer.stop();
            emit followLiveEdgeChanged(false);
        }
    }

    if (!m_dragging) {
        return;
    }

    const int deltaX = event->pos().x() - m_lastMousePos.x();
    m_panOffsetPx -= deltaX;
    m_displayPanOffsetPx = m_panOffsetPx;
    clampPanToContent();
    m_lastMousePos = event->pos();
    update();
}

void GopBarWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) {
        return;
    }

    const bool shouldSelect = m_pressOnGopCard && !m_dragging && m_pressedGopIndex >= 0
        && m_pressedGopIndex < m_gops.size() && gopIndexAtPos(event->pos()) == m_pressedGopIndex;

    if (shouldSelect) {
        emit gopSelected(m_gops.at(m_pressedGopIndex));
    }

    m_dragging = false;
    m_pressOnGopCard = false;
    m_pressedGopIndex = -1;
}

void GopBarWidget::advancePanAnimation()
{
    const double delta = m_panOffsetPx - m_displayPanOffsetPx;
    if (qAbs(delta) < 0.25) {
        m_displayPanOffsetPx = m_panOffsetPx;
        if (!m_dragging) {
            m_panAnimationTimer.stop();
        }
        update();
        return;
    }

    m_displayPanOffsetPx += delta * 0.14;
    update();
}

void GopBarWidget::clampPanToContent()
{
    if (m_gops.isEmpty()) {
        m_panOffsetPx = 0.0;
        m_displayPanOffsetPx = 0.0;
        return;
    }
    const QRect contentRect = rect().adjusted(10, 12, -10, -10);
    const int leftMargin = 88;
    const int cardGap = 16;
    const double drawAreaWidth = qMax(1.0, static_cast<double>(contentRect.width() - leftMargin - 12));
    const double cardWidth = qBound(kMinCardWidth, drawAreaWidth * 0.44, kMaxCardWidth);
    const double effectiveStep = qMax(cardWidth * m_zoomFactor, kMinCardStep);
    const double streamWidth = qMax(0.0, m_gops.size() * effectiveStep + qMax(0, m_gops.size() - 1) * cardGap);
    const double maxPan = qMax(0.0, streamWidth - drawAreaWidth);
    m_panOffsetPx = qBound(0.0, m_panOffsetPx, maxPan);
    m_displayPanOffsetPx = qBound(0.0, m_displayPanOffsetPx, maxPan);
}

} // namespace nccs
