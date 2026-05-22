// GopBarWidget - GOP timeline visualization bar widget

#include "ui/qt/GopBarWidget.h"

#include "ui/qt/DesignTokens.h"
#include "ui/qt/RTSPAnalysisPage.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QPainter>
#include <QCryptographicHash>
#include <QWheelEvent>
#include <cmath>

namespace nccs {

namespace {
namespace c = nccs::tokens::color::chart;
constexpr bool kUseGopGroupView = true;
constexpr int kDragThresholdPx = 6;
constexpr double kMinCardWidth = 220.0;
constexpr double kMaxCardWidth = 340.0;
constexpr double kMinCardStep = 200.0;
constexpr double kMinZoom = 0.65;
constexpr double kMaxZoom = 6.0;
constexpr double kFrameLabelZoomThreshold = 2.2;
constexpr double kFrameIEmphasisZoomThreshold = 1.7;
constexpr double kFrameUnitPx = 14.0;
constexpr int kFrameLeftMargin = 100;
// Critically damped spring: x' = x + (target - x) * (1 - exp(-omega * dt)).
// Higher omega = faster convergence. 18 rad/s lands inside ~150 ms — snappy without overshoot.
constexpr double kAnimOmega = 18.0;
// Below this delta the animation step short-circuits to the target to avoid 1-pixel ringing.
constexpr double kAnimEpsilonPx = 0.25;
constexpr double kAnimEpsilonZoom = 0.0015;
constexpr int kHudFadeInMs = 200;
constexpr int kHudHintVisibleMs = 4500;
constexpr int kHudHintFadeMs = 700;

bool shouldLogHotPath(quint64 count)
{
    return count <= 5 || (count % 100) == 0;
}

QColor frameColor(const NALUInfo& nalu)
{
    if (nalu.type == NALUType::IDR) return QColor(c::idr);
    if (nalu.type == NALUType::SPS || nalu.type == NALUType::PPS) return QColor(c::spsPps);
    return QColor(c::pFrame);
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
        painter.fillRect(ribbonRect, QColor(c::critical));
        painter.setBrush(QColor(c::critical));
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
        painter.fillRect(ribbonRect, QColor(c::damaged));
        painter.setBrush(QColor(c::damaged));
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

    const QColor greenColor = (nalu.type == NALUType::IDR) ? QColor(c::healthy) : QColor(c::healthyMuted);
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
    m_animationClock.start();
}

void GopBarWidget::startAnimation()
{
    if (!m_panAnimationTimer.isActive()) {
        m_animationClock.restart();
        m_panAnimationTimer.start();
    }
}

bool GopBarWidget::gopHorizontalPanLocked() const
{
    return m_useGroupView;
}

void GopBarWidget::updateData(const QVector<NALUInfo>& history, const QVector<GopSummaryItem>& gops)
{
    const QString cacheKey = buildCacheKey(history, gops);
    if (cacheKey == m_lastCacheKey) {
        if (m_useGroupView) {
            update();
        }
        return;
    }
    m_lastCacheKey = cacheKey;
    m_history = history;
    m_gops = gops;
    rebuildFrameCache();
    rebuildGopCache();
    if (m_useGroupView) {
        updateGopData();
    } else {
        updateFrameData();
    }
    update();
}

void GopBarWidget::updateGopData()
{
    const QRect contentRect = rect().adjusted(10, 12, -10, -10);
    const int leftMargin = 88;
    const int cardGap = 16;
    const double drawAreaWidth = qMax(1.0, static_cast<double>(contentRect.width() - leftMargin - 12));
    const double cardWidth = qBound(kMinCardWidth, drawAreaWidth * 0.44, kMaxCardWidth);
    const double effectiveStep = qMax(cardWidth * m_gopViewZoomFactor, kMinCardStep);
    const double totalStreamWidth = qMax(0.0, m_gops.size() * effectiveStep + qMax(0, m_gops.size() - 1) * cardGap - cardGap);
    const double targetPan = qMax(0.0, totalStreamWidth - drawAreaWidth);
    if (m_followLiveEdge || m_useGroupView) {
        m_gopViewPanOffset = targetPan;
        startAnimation();
    } else {
        clampGopPan();
    }
}

void GopBarWidget::updateFrameData()
{
    if (m_followLiveEdge && !m_history.isEmpty()) {
        const double widthPx = width();
        const double drawAreaWidth = qMax(1.0, widthPx - kFrameLeftMargin);
        const double contentWidth = m_history.size() * kFrameUnitPx * m_frameViewZoomFactor;
        const double targetPan = qMax(0.0, contentWidth - drawAreaWidth);
        m_frameViewPanOffset = targetPan;
        startAnimation();
    } else {
        clampFramePan();
    }
}

QString GopBarWidget::buildCacheKey(const QVector<NALUInfo>& history, const QVector<GopSummaryItem>& gops) const
{
    QByteArray key;
    key.reserve((history.size() + gops.size()) * 24);
    key.append(QByteArray::number(history.size()));
    key.append('|');
    key.append(QByteArray::number(gops.size()));
    key.append('|');
    if (!history.isEmpty()) {
        const auto& first = history.first();
        const auto& last = history.last();
        key.append(QByteArray::number(first.timestampMs));
        key.append(':');
        key.append(QByteArray::number(first.size));
        key.append(':');
        key.append(QByteArray::number(last.timestampMs));
        key.append(':');
        key.append(QByteArray::number(last.size));
        key.append(':');
        key.append(QByteArray::number(last.videoFrameNo));
    }
    key.append('|');
    if (!gops.isEmpty()) {
        const auto& first = gops.first();
        const auto& last = gops.last();
        key.append(QByteArray::number(first.gopIndex));
        key.append(':');
        key.append(QByteArray::number(first.frameCount));
        key.append(':');
        key.append(QByteArray::number(last.gopIndex));
        key.append(':');
        key.append(QByteArray::number(last.frameCount));
        key.append(':');
        key.append(QByteArray::number(last.representativeFrameNo));
        key.append(':');
        key.append(QByteArray::number(last.durationMs));
        key.append(':');
        key.append(QByteArray::number(last.lossCount));
        key.append(':');
        key.append(QByteArray::number(last.invalidCount));
        key.append(':');
        key.append(QByteArray::number(static_cast<int>(last.health)));
    }
    return QString::fromLatin1(QCryptographicHash::hash(key, QCryptographicHash::Sha1).toHex());
}

void GopBarWidget::rebuildFrameCache()
{
    QElapsedTimer timer;
    timer.start();

    RTSPAnalysisPage* page = resolvePage(this);
    PacketIndexManager* packetManager = page ? page->packetManager() : nullptr;

    // 增量更新：只处理新增的帧
    const int oldCacheSize = m_frameDisplayWidths.size();
    const int newHistorySize = m_history.size();

    if (oldCacheSize == 0) {
        // 首次构建
        m_frameTotalBytes = 0;
        m_frameDisplayWidths.clear();
        m_frameHealthCache.clear();
        m_frameLossCache.clear();
        m_frameDisplayWidths.reserve(newHistorySize);
        m_frameHealthCache.reserve(newHistorySize);
        m_frameLossCache.reserve(newHistorySize);

        for (const auto& nalu : m_history) {
            const qint64 widthSeed = qMax(1, nalu.size);
            m_frameTotalBytes += widthSeed;
            m_frameDisplayWidths.append(widthSeed);

            PacketSummary::Health frameHealth = PacketSummary::HEALTHY;
            int frameLoss = 0;
            if (packetManager && nalu.videoFrameNo > 0) {
                frameHealth = packetManager->getFrameHealthStatus(nalu.videoFrameNo);
                frameLoss = static_cast<int>(packetManager->getFrameLossCount(nalu.videoFrameNo));
                const QVector<int> legacyHealth = packetManager->getFrameHealthMap(nalu.videoFrameNo);
                int probeLoss = 0;
                for (int status : legacyHealth) {
                    probeLoss += (status == 1);
                }
                if (probeLoss > 0 && frameHealth == PacketSummary::HEALTHY) {
                    frameHealth = (nalu.type == NALUType::IDR)
                        ? PacketSummary::CRITICAL
                        : PacketSummary::DAMAGED;
                }
                frameLoss = qMax(frameLoss, probeLoss);
            }
            m_frameHealthCache.append(frameHealth);
            m_frameLossCache.append(frameLoss);
        }
    } else if (newHistorySize > oldCacheSize) {
        // Fix: Refresh health status for ALL existing frames (not just new ones)
        // This ensures P frames don't appear "stuck" when their health updates
        if (packetManager) {
            for (int i = 0; i < oldCacheSize; ++i) {
                if (i < m_frameHealthCache.size() && i < m_history.size()) {
                    const auto& nalu = m_history.at(i);
                    PacketSummary::Health frameHealth = packetManager->getFrameHealthStatus(nalu.videoFrameNo);
                    int frameLoss = static_cast<int>(packetManager->getFrameLossCount(nalu.videoFrameNo));
                    const QVector<int> legacyHealth = packetManager->getFrameHealthMap(nalu.videoFrameNo);
                    int probeLoss = 0;
                    for (int status : legacyHealth) {
                        probeLoss += (status == 1);
                    }
                    if (probeLoss > 0 && frameHealth == PacketSummary::HEALTHY) {
                        frameHealth = (nalu.type == NALUType::IDR)
                            ? PacketSummary::CRITICAL
                            : PacketSummary::DAMAGED;
                    }
                    m_frameHealthCache[i] = frameHealth;
                    m_frameLossCache[i] = qMax(frameLoss, probeLoss);
                }
            }
        }

        // 增量追加新帧
        for (int i = oldCacheSize; i < newHistorySize; ++i) {
            const auto& nalu = m_history.at(i);
            const qint64 widthSeed = qMax(1, nalu.size);
            m_frameTotalBytes += widthSeed;
            m_frameDisplayWidths.append(widthSeed);

            PacketSummary::Health frameHealth = PacketSummary::HEALTHY;
            int frameLoss = 0;
            if (packetManager && nalu.videoFrameNo > 0) {
                frameHealth = packetManager->getFrameHealthStatus(nalu.videoFrameNo);
                frameLoss = static_cast<int>(packetManager->getFrameLossCount(nalu.videoFrameNo));
                const QVector<int> legacyHealth = packetManager->getFrameHealthMap(nalu.videoFrameNo);
                int probeLoss = 0;
                for (int status : legacyHealth) {
                    probeLoss += (status == 1);
                }
                if (probeLoss > 0 && frameHealth == PacketSummary::HEALTHY) {
                    frameHealth = (nalu.type == NALUType::IDR)
                        ? PacketSummary::CRITICAL
                        : PacketSummary::DAMAGED;
                }
                frameLoss = qMax(frameLoss, probeLoss);
            }
            m_frameHealthCache.append(frameHealth);
            m_frameLossCache.append(frameLoss);
        }
    } else if (newHistorySize < oldCacheSize) {
        // 历史被清空或缩小，重建
        m_frameTotalBytes = 0;
        m_frameDisplayWidths.clear();
        m_frameHealthCache.clear();
        m_frameLossCache.clear();
        m_frameDisplayWidths.reserve(newHistorySize);
        m_frameHealthCache.reserve(newHistorySize);
        m_frameLossCache.reserve(newHistorySize);

        for (const auto& nalu : m_history) {
            const qint64 widthSeed = qMax(1, nalu.size);
            m_frameTotalBytes += widthSeed;
            m_frameDisplayWidths.append(widthSeed);

            PacketSummary::Health frameHealth = PacketSummary::HEALTHY;
            int frameLoss = 0;
            if (packetManager && nalu.videoFrameNo > 0) {
                frameHealth = packetManager->getFrameHealthStatus(nalu.videoFrameNo);
                frameLoss = static_cast<int>(packetManager->getFrameLossCount(nalu.videoFrameNo));
                const QVector<int> legacyHealth = packetManager->getFrameHealthMap(nalu.videoFrameNo);
                int probeLoss = 0;
                for (int status : legacyHealth) {
                    probeLoss += (status == 1);
                }
                if (probeLoss > 0 && frameHealth == PacketSummary::HEALTHY) {
                    frameHealth = (nalu.type == NALUType::IDR)
                        ? PacketSummary::CRITICAL
                        : PacketSummary::DAMAGED;
                }
                frameLoss = qMax(frameLoss, probeLoss);
            }
            m_frameHealthCache.append(frameHealth);
            m_frameLossCache.append(frameLoss);
        }
    }

    m_lastCachedFrameCount = newHistorySize;

    static quint64 s_frameCacheCount = 0;
    ++s_frameCacheCount;
    if (shouldLogHotPath(s_frameCacheCount)) {
        qDebug() << "[GopBar][FrameCache]"
                 << "history=" << m_history.size()
                 << "cached=" << m_frameDisplayWidths.size()
                 << "totalBytes=" << m_frameTotalBytes
                 << "incremental=" << (oldCacheSize > 0 && newHistorySize > oldCacheSize)
                 << "elapsedMs=" << timer.elapsed();
    }
}

void GopBarWidget::rebuildGopCache()
{
    QElapsedTimer timer;
    timer.start();
    static quint64 s_gopCacheCount = 0;
    ++s_gopCacheCount;
    if (shouldLogHotPath(s_gopCacheCount)) {
        qDebug() << "[GopBar][GopCache]"
                 << "history=" << m_history.size()
                 << "spans=" << m_gops.size()
                 << "elapsedMs=" << timer.elapsed();
    }
}

void GopBarWidget::setGroupViewEnabled(bool enabled)
{
    if (m_useGroupView == enabled) {
        return;
    }
    m_useGroupView = enabled;
    m_dragging = false;
    // Resume follow-live on every view switch — the user probably wants the latest content.
    // Each view keeps its own pan/zoom target, so the next paint animates smoothly from where it left off.
    m_followLiveEdge = true;
    if (m_useGroupView) {
        clampGopPan();
        updateGopData();
    } else {
        clampFramePan();
        updateFrameData();
    }
    startAnimation();
    update();
    emit viewModeChanged(m_useGroupView);
    emit followLiveEdgeChanged(m_followLiveEdge);
}

void GopBarWidget::setFollowLiveEdge(bool enabled)
{
    if (m_useGroupView) {
        enabled = true;
    }
    if (m_followLiveEdge == enabled) {
        return;
    }
    m_followLiveEdge = enabled;
    if (m_followLiveEdge) {
        if (m_useGroupView) {
            updateGopData();
        } else {
            updateFrameData();
        }
        startAnimation();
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

    painter.setPen(QColor(c::labelOnBand));
    painter.setFont(QFont("Segoe UI", 10, QFont::DemiBold));
    painter.drawText(QRect(contentRect.left(), contentRect.top(), contentRect.width(), titleHeight),
                     Qt::AlignLeft | Qt::AlignTop,
                     "GOP stream");

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(c::gutterBg));
    painter.drawRect(QRect(contentRect.left(), bodyTop - 2, leftMargin - 12, cardHeight));
    painter.setPen(QColor(c::labelOnBand));
    painter.setFont(QFont("Segoe UI", 9, QFont::Bold));
    painter.drawText(QRect(contentRect.left() + 6, cardTop + 4, leftMargin - 18, cardHeight - 8),
        Qt::AlignRight | Qt::AlignTop, "GOP");
    painter.drawText(QRect(contentRect.left() + 6, cardTop + cardHeight - ribbonHeight - 8, leftMargin - 18, ribbonHeight),
        Qt::AlignRight | Qt::AlignVCenter, "health");

    if (m_gops.isEmpty()) {
        painter.setPen(QColor(c::placeholder));
        painter.setFont(QFont("Segoe UI", 10));
        painter.drawText(QRect(contentRect.left() + leftMargin, bodyTop,
                               contentRect.width() - leftMargin, cardHeight),
                         Qt::AlignLeft | Qt::AlignVCenter,
                         "Waiting for first IDR...");
        return;
    }

    const double drawAreaWidth = contentRect.width() - leftMargin - 12;
    const double cardWidth = qBound(kMinCardWidth, drawAreaWidth * 0.40, kMaxCardWidth);
    const double effectiveStep = qMax(cardWidth * m_gopViewZoomDisplay, kMinCardStep);
    const double animatedPan = m_gopViewDisplayPan;
    const double minVisibleX = contentRect.left() + leftMargin;
    double currentX = minVisibleX - animatedPan;

    const double visibleLeft = contentRect.left() + leftMargin;
    const double visibleRight = contentRect.right();
    for (int i = 0; i < m_gops.size(); ++i) {
        const auto& span = m_gops.at(i);
        const double drawWidth = effectiveStep - 1.0;
        const QRectF cardRect(currentX, cardTop, drawWidth, cardHeight);
        currentX += effectiveStep + cardGap;

        m_gopCardRects.push_back(cardRect);
        if (cardRect.right() < visibleLeft) {
            continue;
        }
        if (cardRect.left() > visibleRight) {
            break;
        }

        const QColor fill = span.health == PacketSummary::CRITICAL ? QColor(c::critical)
            : (span.health == PacketSummary::DAMAGED ? QColor(c::damaged) : QColor(c::healthy));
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

        const QString stageLabel = (i == m_gops.size() - 1) ? QString("LIVE") : QString("DONE");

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
        painter.fillRect(ribbonRect, QColor(c::ribbonDark));
        painter.setPen(Qt::white);
        painter.setFont(QFont("Segoe UI", 8, QFont::Bold));
        painter.drawText(ribbonRect, Qt::AlignCenter,
                         QString("%1 | Representative frame #%2").arg(stageLabel).arg(span.representativeFrameNo));
    }

}

void GopBarWidget::paintFrameView(QPainter& painter)
{
    const double widthPx = width();
    const double heightPx = height() - 25;  // Leave space for legend
    const int leftMargin = kFrameLeftMargin;

    const int ribbonHeight = qBound(20, static_cast<int>(heightPx * 0.25), 25);
    const int ribbonY = static_cast<int>(heightPx) - ribbonHeight - 5;
    const int mainBarGap = 8;
    const int mainBarY = 10;
    int mainBarHeight = ribbonY - mainBarY - mainBarGap;
    if (mainBarHeight < 20) {
        mainBarHeight = 20;
    }

    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor(c::gutterBg));
    painter.drawRect(0, 0, leftMargin - 10, static_cast<int>(heightPx));

    painter.setPen(QColor(c::labelOnBand));
    painter.setFont(QFont("Segoe UI", 9, QFont::Bold));
    painter.drawText(QRect(5, mainBarY, leftMargin - 15, mainBarHeight),
        Qt::AlignRight | Qt::AlignVCenter, "Frame");
    painter.drawText(QRect(5, ribbonY, leftMargin - 15, ribbonHeight),
        Qt::AlignRight | Qt::AlignVCenter, "OK");

    if (m_history.isEmpty()) {
        return;
    }

    const double blockWidth = kFrameUnitPx * m_frameViewZoomDisplay;
    double currentX = leftMargin - m_frameViewDisplayPan;

    RTSPAnalysisPage* page = resolvePage(this);
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    const bool backendConnected = page && page->m_probeClient && page->m_probeClient->isConnected();
    const bool dataTimeout = page && page->m_useBackendTruth && backendConnected
        && (page->m_lastBackendDataTime > 0)
        && ((now - page->m_lastBackendDataTime) > 3000);

    for (int i = 0; i < m_history.size(); ++i) {
        const auto& nalu = m_history[i];

        if (currentX >= widthPx) {
            break;
        }
        if (currentX + blockWidth <= leftMargin) {
            currentX += blockWidth;
            continue;
        }

        double drawX = qMax(static_cast<double>(leftMargin), currentX);
        double drawWidth = blockWidth - (drawX - currentX);
        if (drawX + drawWidth > widthPx) {
            drawWidth = widthPx - drawX;
        }
        if (drawWidth <= 0.5) {
            currentX += blockWidth;
            continue;
        }

        if (nalu.type == NALUType::IDR) {
            painter.fillRect(QRectF(drawX - 4, 0, 3, heightPx), QColor(c::dividerStrong));
            painter.setPen(Qt::white);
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
        painter.fillRect(ribbonRect, QColor(c::ribbonLite));

        if (i < m_frameHealthCache.size() && i < m_frameLossCache.size()) {
            paintFrameHealthRibbon(painter,
                                   ribbonRect,
                                   QRectF(drawX + drawWidth / 2, ribbonY, drawWidth / 2, ribbonHeight),
                                   nalu,
                                   m_frameHealthCache.at(i),
                                   dataTimeout,
                                   m_frameLossCache.at(i),
                                   drawWidth);
        }

        if (drawWidth > 20) {
            painter.setPen(Qt::white);
            const int labelWeight = (nalu.type == NALUType::IDR && m_frameViewZoomDisplay >= kFrameIEmphasisZoomThreshold)
                ? QFont::Black
                : QFont::Bold;
            painter.setFont(QFont("Segoe UI", nalu.type == NALUType::IDR ? 9 : 8, labelWeight));
            painter.drawText(barRect, Qt::AlignCenter, frameLabel(nalu));
        }

        if (drawWidth > 42 || (nalu.type == NALUType::IDR && m_frameViewZoomDisplay >= kFrameLabelZoomThreshold)) {
            painter.setPen(nalu.type == NALUType::IDR ? QColor(c::criticalDark) : QColor(c::labelOnBand));
            painter.setFont(QFont("Segoe UI", nalu.type == NALUType::IDR ? 8 : 7, QFont::Bold));
            painter.drawText(barRect.adjusted(6, 2, -6, -4), Qt::AlignTop | Qt::AlignRight,
                             QString("#%1").arg(nalu.videoFrameNo));
        }

        if (nalu.type == NALUType::IDR && drawWidth > 30) {
            painter.setPen(Qt::white);
            painter.setFont(QFont("Segoe UI", 7, QFont::DemiBold));
            painter.drawText(barRect.adjusted(0, 2, 0, -2), Qt::AlignTop | Qt::AlignHCenter, "IDR");
        }

        currentX += blockWidth;
    }

}

void GopBarWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.fillRect(rect(), QColor(c::canvasBg));

    if (m_hintStartMs == 0) {
        m_hintStartMs = QDateTime::currentMSecsSinceEpoch();
        // Re-trigger one repaint after the hint fade-out completes so the HUD redraws clean.
        QTimer::singleShot(kHudHintVisibleMs + kHudHintFadeMs + 50, this, qOverload<>(&QWidget::update));
    }

    if (m_history.isEmpty()) {
        painter.setPen(QColor(c::placeholder));
        painter.drawText(rect(), Qt::AlignCenter, "Waiting for GOP data...");
        paintControlHud(painter);
        return;
    }

    if (kUseGopGroupView && m_useGroupView) {
        paintGopView(painter);
        paintControlHud(painter);
        return;
    }

    paintFrameView(painter);

    const int legendHeight = 25;
    const int legendY = height() - legendHeight;
    const int legendPadX = 12;
    const int swatchSize = 12;
    const int swatchTextGap = 6;
    const int itemGap = 22;

    painter.fillRect(0, legendY, width(), legendHeight, QColor(c::legendBg));
    painter.setPen(QColor(c::dividerMuted));
    painter.drawLine(0, legendY, width(), legendY);

    painter.setFont(QFont("Segoe UI", 9, QFont::Bold));
    QFontMetrics fm(painter.font());

    auto drawSwatchItem = [&](int& x, const QColor& color, const QString& label) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        const int swatchY = legendY + (legendHeight - swatchSize) / 2;
        painter.drawRoundedRect(QRectF(x, swatchY, swatchSize, swatchSize), 2.0, 2.0);
        x += swatchSize + swatchTextGap;
        const int textWidth = fm.horizontalAdvance(label);
        painter.setPen(QColor(c::labelOnBand));
        painter.drawText(QRect(x, legendY, textWidth, legendHeight),
                         Qt::AlignLeft | Qt::AlignVCenter, label);
        x += textWidth + itemGap;
    };

    auto drawDotItem = [&](int& x, const QColor& color, const QString& label) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(color);
        const int dotSize = 10;
        const int dotY = legendY + (legendHeight - dotSize) / 2;
        painter.drawEllipse(QRectF(x + 1, dotY, dotSize, dotSize));
        x += dotSize + swatchTextGap + 2;
        const int textWidth = fm.horizontalAdvance(label);
        painter.setPen(QColor(c::labelOnBand));
        painter.drawText(QRect(x, legendY, textWidth, legendHeight),
                         Qt::AlignLeft | Qt::AlignVCenter, label);
        x += textWidth + itemGap;
    };

    int cursor = legendPadX;
    drawSwatchItem(cursor, QColor(c::idr),    "IDR");
    drawSwatchItem(cursor, QColor(c::pFrame), "P / B");
    drawSwatchItem(cursor, QColor(c::spsPps), "SPS / PPS");

    // Visual separator between frame-type and health-state groups
    painter.setPen(QColor(c::dividerMuted));
    painter.drawLine(cursor - itemGap / 2, legendY + 5,
                     cursor - itemGap / 2, legendY + legendHeight - 5);

    drawDotItem(cursor, QColor(c::healthy),  "OK");
    drawDotItem(cursor, QColor(c::damaged),  "Damaged");
    drawDotItem(cursor, QColor(c::critical), "Loss");

    paintControlHud(painter);
}

void GopBarWidget::wheelEvent(QWheelEvent* event)
{
    const QPointF cursorPos = event->position();
    const QRect contentRect = rect().adjusted(10, 12, -10, -10);
    const int leftMargin = 88;
    const double contentLeft = contentRect.left() + leftMargin;
    const double cursorContentX = cursorPos.x() - contentLeft;

    // Horizontal scroll or Shift+wheel = pan, not zoom.
    const bool isPanScroll = event->angleDelta().x() != 0 || (event->modifiers() & Qt::ShiftModifier);
    if (isPanScroll) {
        if (m_useGroupView && gopHorizontalPanLocked()) {
            event->accept();
            return;
        }
        const double deltaPx = (event->angleDelta().x() != 0)
            ? -event->angleDelta().x()
            : -event->angleDelta().y();
        if (m_followLiveEdge) {
            m_followLiveEdge = false;
            emit followLiveEdgeChanged(false);
        }
        if (m_useGroupView) {
            m_gopViewPanOffset += deltaPx * 0.8;
            clampGopPan();
        } else {
            m_frameViewPanOffset += deltaPx * 0.8;
            clampFramePan();
        }
        startAnimation();
        event->accept();
        return;
    }

    if (m_useGroupView) {
        const double oldZoom = m_gopViewZoomFactor;
        const double step = event->angleDelta().y() > 0 ? 1.12 : (1.0 / 1.12);
        m_gopViewZoomFactor = qBound(kMinZoom, oldZoom * step, kMaxZoom);

        if (!gopHorizontalPanLocked() && m_followLiveEdge) {
            m_followLiveEdge = false;
            emit followLiveEdgeChanged(false);
        }
        if (gopHorizontalPanLocked()) {
            m_followLiveEdge = true;
            updateGopData();
        } else {
            // Pin the stream point under the cursor while zooming.
            const double streamPoint = (cursorContentX + m_gopViewPanOffset) / qMax(0.01, oldZoom);
            m_gopViewPanOffset = streamPoint * m_gopViewZoomFactor - cursorContentX;
            clampGopPan();
        }
    } else {
        const double frameCursorX = cursorPos.x() - static_cast<double>(kFrameLeftMargin);
        const double oldZoom = m_frameViewZoomFactor;
        const double step = event->angleDelta().y() > 0 ? 1.12 : (1.0 / 1.12);
        m_frameViewZoomFactor = qBound(kMinZoom, oldZoom * step, kMaxZoom);

        // Zoom while keeping the frame under the cursor pinned.
        const double framePoint = (frameCursorX + m_frameViewPanOffset) / qMax(0.01, oldZoom);
        m_frameViewPanOffset = framePoint * m_frameViewZoomFactor - frameCursorX;
        clampFramePan();
    }
    startAnimation();
    event->accept();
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
    if (m_useGroupView && gopHorizontalPanLocked()) {
        return;
    }

    if (event->buttons() & Qt::LeftButton) {
        const int deltaX = event->pos().x() - m_lastMousePos.x();
        if (!m_dragging && qAbs(deltaX) >= kDragThresholdPx) {
            m_dragging = true;
            m_pressOnGopCard = false;
            m_pressedGopIndex = -1;
            if (m_followLiveEdge) {
                m_followLiveEdge = false;
                emit followLiveEdgeChanged(false);
            }
            // Don't stop the timer — an in-flight zoom animation should still converge.
            // advancePanAnimation() will reach steady state and stop itself.
        }
    }

    if (!m_dragging) {
        return;
    }

    const int deltaX = event->pos().x() - m_lastMousePos.x();
    // Direct manipulation — write display = target so the drag tracks the cursor 1:1 with no spring lag.
    if (m_useGroupView) {
        m_gopViewPanOffset += deltaX;
        clampGopPan();
        m_gopViewDisplayPan = m_gopViewPanOffset;
    } else {
        m_frameViewPanOffset += deltaX;
        clampFramePan();
        m_frameViewDisplayPan = m_frameViewPanOffset;
    }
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
    // Frame-rate-independent critically damped step: alpha = 1 - exp(-omega * dt).
    // dt clamped to 1..100 ms to stay numerically sane after a stall (e.g. tab inactive).
    const qint64 dtMs = qBound<qint64>(qint64(1), m_animationClock.restart(), qint64(100));
    const double dt = static_cast<double>(dtMs) / 1000.0;
    const double alpha = 1.0 - std::exp(-kAnimOmega * dt);

    bool stillAnimating = false;
    auto stepLinear = [&](double target, double& display, double eps) {
        const double delta = target - display;
        if (std::fabs(delta) < eps) {
            display = target;
            return;
        }
        display += delta * alpha;
        stillAnimating = true;
    };

    stepLinear(m_gopViewPanOffset, m_gopViewDisplayPan, kAnimEpsilonPx);
    stepLinear(m_gopViewZoomFactor, m_gopViewZoomDisplay, kAnimEpsilonZoom);
    stepLinear(m_frameViewPanOffset, m_frameViewDisplayPan, kAnimEpsilonPx);
    stepLinear(m_frameViewZoomFactor, m_frameViewZoomDisplay, kAnimEpsilonZoom);

    // Keep running while dragging (incoming deltas) or visibly animating. Follow-live alone
    // doesn't justify spinning — updateGopData/updateFrameData re-arm the timer when new data
    // shifts the target, and the HUD pulse arms its own one-shot repaint while LIVE.
    if (!stillAnimating && !m_dragging) {
        m_panAnimationTimer.stop();
    }
    update();
}

void GopBarWidget::paintControlHud(QPainter& painter)
{
    painter.save();

    // ---- Top-right status pill: MODE | ZOOM | LIVE/PAUSED | COUNT --------------------------
    const QString modeText = m_useGroupView ? QStringLiteral("GOP") : QStringLiteral("FRAME");
    const double displayZoom = m_useGroupView ? m_gopViewZoomDisplay : m_frameViewZoomDisplay;
    const QString zoomText = QString::number(displayZoom, 'f', 2) + QStringLiteral("×");
    const QString liveText = m_followLiveEdge ? QStringLiteral("LIVE") : QStringLiteral("PAUSED");
    const int itemCount = m_useGroupView ? m_gops.size() : m_history.size();
    const QString countText = m_useGroupView
        ? QString::number(itemCount) + QStringLiteral(" GOPs")
        : QString::number(itemCount) + QStringLiteral(" frames");

    const QFont chipFont("Segoe UI", 8, QFont::DemiBold);
    const QFont chipFontBold("Segoe UI", 8, QFont::Bold);
    painter.setFont(chipFont);
    const QFontMetrics chipFm(chipFont);
    const int chipPadH = 8;
    const int chipPadV = 4;
    const int chipGap = 6;
    const int pillPadX = 10;
    const int pillPadY = 6;
    const int dotRadius = 4;

    // Build chip list: each entry is (text, accentColor, leadingDot)
    struct Chip { QString text; QColor accent; bool dot; };
    const QVector<Chip> chips = {
        { modeText,  QColor(c::pFrame),   false },
        { zoomText,  QColor(c::labelOnBand), false },
        { liveText,  m_followLiveEdge ? QColor(c::healthy) : QColor(c::placeholder), true },
        { countText, QColor(c::labelOnBand), false },
    };

    int chipsWidth = 0;
    for (const Chip& chip : chips) {
        chipsWidth += chipFm.horizontalAdvance(chip.text) + chipPadH * 2;
        if (chip.dot) chipsWidth += dotRadius * 2 + 4;
    }
    chipsWidth += chipGap * (chips.size() - 1);

    const int chipHeight = chipFm.height() + chipPadV * 2;
    const int pillHeight = chipHeight + pillPadY * 2;
    const int pillWidth = chipsWidth + pillPadX * 2;
    const int pillX = width() - pillWidth - 10;
    const int pillY = 6;

    // Pill backdrop — light, theme-consistent
    painter.setPen(QPen(QColor(c::dividerMuted), 1.0));
    painter.setBrush(QColor(255, 255, 255, 235));
    painter.drawRoundedRect(QRect(pillX, pillY, pillWidth, pillHeight), 10, 10);

    int cx = pillX + pillPadX;
    const int chipY = pillY + pillPadY;
    for (int i = 0; i < chips.size(); ++i) {
        const Chip& chip = chips.at(i);
        int chipW = chipFm.horizontalAdvance(chip.text) + chipPadH * 2;
        if (chip.dot) chipW += dotRadius * 2 + 4;
        const QRect chipRect(cx, chipY, chipW, chipHeight);
        // Chip background — subtle tint of the accent
        QColor bg = chip.accent;
        bg.setAlpha(28);
        painter.setPen(Qt::NoPen);
        painter.setBrush(bg);
        painter.drawRoundedRect(chipRect, 6, 6);

        int textX = chipRect.left() + chipPadH;
        if (chip.dot) {
            const int dotCenterY = chipRect.center().y();
            painter.setBrush(chip.accent);
            painter.drawEllipse(QPoint(textX + dotRadius, dotCenterY), dotRadius, dotRadius);
            // Pulse ring when LIVE to telegraph "actively following"
            if (m_followLiveEdge && i == 2) {
                const qint64 phase = QDateTime::currentMSecsSinceEpoch() % 1400;
                const double t = phase / 1400.0;
                QColor ring = chip.accent;
                ring.setAlphaF(qMax(0.0, 0.55 - t * 0.55));
                painter.setPen(QPen(ring, 1.2));
                painter.setBrush(Qt::NoBrush);
                const double r = dotRadius + 2.0 + t * 4.0;
                painter.drawEllipse(QPointF(textX + dotRadius, dotCenterY), r, r);
            }
            textX += dotRadius * 2 + 4;
        }
        painter.setPen(chip.accent.darker(150));
        painter.setFont(chipFontBold);
        painter.drawText(QRect(textX, chipRect.top(), chipRect.right() - textX - chipPadH, chipRect.height()),
                         Qt::AlignVCenter | Qt::AlignLeft, chip.text);

        cx += chipW + chipGap;
    }

    // Repaint while LIVE so the dot pulse keeps animating.
    if (m_followLiveEdge) {
        QTimer::singleShot(48, this, qOverload<>(&QWidget::update));
    }

    // ---- Bottom scrollbar (mini-map) — shows visible window relative to total content ------
    const int sbHeight = 3;
    const int sbY = m_useGroupView ? height() - sbHeight - 2 : height() - 25 - sbHeight - 1;
    const int sbX = m_useGroupView ? 12 : kFrameLeftMargin;
    const int sbW = width() - sbX - 12;

    double contentWidth = 0.0;
    double viewportWidth = 0.0;
    double pan = 0.0;
    if (m_useGroupView && !m_gops.isEmpty()) {
        const QRect contentRect = rect().adjusted(10, 12, -10, -10);
        const int leftMargin = 88;
        const int cardGap = 16;
        const double drawAreaWidth = qMax(1.0, static_cast<double>(contentRect.width() - leftMargin - 12));
        const double cardWidth = qBound(kMinCardWidth, drawAreaWidth * 0.44, kMaxCardWidth);
        const double effectiveStep = qMax(cardWidth * m_gopViewZoomDisplay, kMinCardStep);
        contentWidth = m_gops.size() * effectiveStep + qMax(0, m_gops.size() - 1) * cardGap;
        viewportWidth = drawAreaWidth;
        pan = m_gopViewDisplayPan;
    } else if (!m_useGroupView && !m_history.isEmpty()) {
        const double widthPx = width();
        contentWidth = m_history.size() * kFrameUnitPx * m_frameViewZoomDisplay;
        viewportWidth = qMax(1.0, widthPx - kFrameLeftMargin);
        pan = m_frameViewDisplayPan;
    }

    if (contentWidth > viewportWidth && sbW > 20) {
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(c::dividerMuted));
        painter.drawRoundedRect(QRect(sbX, sbY, sbW, sbHeight), sbHeight / 2.0, sbHeight / 2.0);

        const double thumbRatio = qBound(0.04, viewportWidth / contentWidth, 1.0);
        const double thumbW = sbW * thumbRatio;
        const double maxPan = qMax(1.0, contentWidth - viewportWidth);
        const double thumbX = sbX + (pan / maxPan) * (sbW - thumbW);
        painter.setBrush(QColor(c::pFrame));
        painter.drawRoundedRect(QRectF(thumbX, sbY, thumbW, sbHeight), sbHeight / 2.0, sbHeight / 2.0);
    }

    // ---- First-paint hint toast — fades out after kHudHintVisibleMs ------------------------
    const qint64 elapsed = QDateTime::currentMSecsSinceEpoch() - m_hintStartMs;
    if (elapsed < kHudHintVisibleMs + kHudHintFadeMs) {
        double opacity = 1.0;
        if (elapsed < kHudFadeInMs) {
            opacity = static_cast<double>(elapsed) / kHudFadeInMs;
        } else if (elapsed > kHudHintVisibleMs) {
            opacity = 1.0 - static_cast<double>(elapsed - kHudHintVisibleMs) / kHudHintFadeMs;
        }
        opacity = qBound(0.0, opacity, 1.0);

        const QString hint = QStringLiteral("Scroll = Zoom  ·  Shift+Scroll = Pan  ·  Drag = Pan  ·  Click GOP = Inspect");
        const QFont hintFont("Segoe UI", 9, QFont::DemiBold);
        painter.setFont(hintFont);
        const QFontMetrics hintFm(hintFont);
        const int toastPadX = 14;
        const int toastPadY = 6;
        const int toastW = hintFm.horizontalAdvance(hint) + toastPadX * 2;
        const int toastH = hintFm.height() + toastPadY * 2;
        const int toastX = (width() - toastW) / 2;
        const int toastY = height() - toastH - (m_useGroupView ? 14 : 38);

        painter.setOpacity(opacity);
        painter.setPen(QPen(QColor(c::dividerStrong), 1.0));
        painter.setBrush(QColor(255, 255, 255, 245));
        painter.drawRoundedRect(QRect(toastX, toastY, toastW, toastH), 8, 8);
        painter.setPen(QColor(c::labelOnBand));
        painter.drawText(QRect(toastX, toastY, toastW, toastH), Qt::AlignCenter, hint);
        painter.setOpacity(1.0);
    }

    painter.restore();
}

void GopBarWidget::clampGopPan()
{
    if (m_gops.isEmpty()) {
        m_gopViewPanOffset = 0.0;
        m_gopViewDisplayPan = 0.0;
        return;
    }
    const QRect contentRect = rect().adjusted(10, 12, -10, -10);
    const int leftMargin = 88;
    const int cardGap = 16;
    const double drawAreaWidth = qMax(1.0, static_cast<double>(contentRect.width() - leftMargin - 12));
    const double cardWidth = qBound(kMinCardWidth, drawAreaWidth * 0.44, kMaxCardWidth);
    const double effectiveStep = qMax(cardWidth * m_gopViewZoomFactor, kMinCardStep);
    const double streamWidth = qMax(0.0, m_gops.size() * effectiveStep + qMax(0, m_gops.size() - 1) * cardGap);
    const double maxPan = qMax(0.0, streamWidth - drawAreaWidth);
    m_gopViewPanOffset = qBound(0.0, m_gopViewPanOffset, maxPan);
    m_gopViewDisplayPan = qBound(0.0, m_gopViewDisplayPan, maxPan);
}

void GopBarWidget::clampFramePan()
{
    if (m_history.isEmpty()) {
        m_frameViewPanOffset = 0.0;
        m_frameViewDisplayPan = 0.0;
        return;
    }
    const double widthPx = width();
    const double drawAreaWidth = qMax(1.0, widthPx - kFrameLeftMargin);
    const double contentWidth = m_history.size() * kFrameUnitPx * m_frameViewZoomFactor;
    const double maxPan = qMax(0.0, contentWidth - drawAreaWidth);
    m_frameViewPanOffset = qBound(0.0, m_frameViewPanOffset, maxPan);
    m_frameViewDisplayPan = qBound(0.0, m_frameViewDisplayPan, maxPan);
}

} // namespace nccs
