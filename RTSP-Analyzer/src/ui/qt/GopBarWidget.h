#pragma once

// GopBarWidget - GOP timeline visualization bar widget

#include <QWidget>
#include <QVector>
#include "analysis/NALUParser.h"

namespace nccs {

class GopBarWidget : public QWidget {
    Q_OBJECT
public:
    explicit GopBarWidget(QWidget* parent = nullptr);

    void updateData(const QVector<NALUInfo>& history);
    void setGroupViewEnabled(bool enabled);
    bool groupViewEnabled() const { return m_useGroupView; }

signals:
    void gopSelected(uint64_t representativeFrameNo,
                     qint64 startTimestampMs,
                     qint64 durationMs,
                     int frameCount,
                     int invalidCount,
                     int lossCount,
                     int health);
    void viewModeChanged(bool groupView);

protected:
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    QVector<NALUInfo> m_history;
    double m_zoomFactor = 1.0;
    double m_panOffsetPx = 0.0;
    bool m_dragging = false;
    bool m_useGroupView = false;
    QPoint m_lastMousePos;
};

} // namespace nccs
