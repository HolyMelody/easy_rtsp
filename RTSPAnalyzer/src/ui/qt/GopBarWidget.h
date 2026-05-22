#pragma once

// GopBarWidget - GOP timeline visualization bar widget

#include <QWidget>
#include <QVector>
#include <QRectF>
#include <QTimer>
#include <QElapsedTimer>
#include "analysis/RTSPDataModels.h"

namespace nccs {

class GopBarWidget : public QWidget {
    Q_OBJECT
public:
    explicit GopBarWidget(QWidget* parent = nullptr);

    void updateData(const QVector<NALUInfo>& history, const QVector<GopSummaryItem>& gops);
    void setGroupViewEnabled(bool enabled);
    bool groupViewEnabled() const { return m_useGroupView; }
    void setFollowLiveEdge(bool enabled);
    bool followLiveEdge() const { return m_followLiveEdge; }

signals:
    void gopSelected(const nccs::GopSummaryItem& gop);
    void viewModeChanged(bool groupView);
    void followLiveEdgeChanged(bool enabled);

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    bool gopHorizontalPanLocked() const;
    void paintGopView(QPainter& painter);
    void paintFrameView(QPainter& painter);
    void paintControlHud(QPainter& painter);
    int gopIndexAtPos(const QPoint& pos) const;
    void rebuildFrameCache();
    void rebuildGopCache();
    void updateGopData();
    void updateFrameData();
    void clampGopPan();
    void clampFramePan();
    void advancePanAnimation();
    void startAnimation();
    QString buildCacheKey(const QVector<NALUInfo>& history, const QVector<GopSummaryItem>& gops) const;
    QVector<NALUInfo> m_history;
    QVector<GopSummaryItem> m_gops;
    QVector<QRectF> m_gopCardRects;
    QVector<qint64> m_frameDisplayWidths;
    QVector<PacketSummary::Health> m_frameHealthCache;
    QVector<int> m_frameLossCache;
    qint64 m_frameTotalBytes = 0;
    QString m_lastCacheKey;
    int m_lastCachedFrameCount = 0;  // 上次缓存的帧数，用于增量更新
    // Per-view target + animated display values. paint*() reads display, all inputs write target.
    double m_gopViewZoomFactor = 1.0;
    double m_gopViewZoomDisplay = 1.0;
    double m_gopViewPanOffset = 0.0;
    double m_gopViewDisplayPan = 0.0;
    double m_frameViewZoomFactor = 1.0;
    double m_frameViewZoomDisplay = 1.0;
    double m_frameViewPanOffset = 0.0;
    double m_frameViewDisplayPan = 0.0;
    QTimer m_panAnimationTimer;
    QElapsedTimer m_animationClock;
    qint64 m_hintStartMs = 0;  // ms since widget first painted; drives hint fade-out
    bool m_dragging = false;
    bool m_useGroupView = false;
    bool m_followLiveEdge = true;
    bool m_pressOnGopCard = false;
    int m_pressedGopIndex = -1;
    QPoint m_lastMousePos;
};

} // namespace nccs
