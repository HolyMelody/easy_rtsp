#pragma once

// GopBarWidget - GOP timeline visualization bar widget

#include <QWidget>
#include <QVector>
#include "analysis/NALUParser.h"

namespace nccs {

class RTSPAnalysisPage;

class GopBarWidget : public QWidget {
    Q_OBJECT
public:
    explicit GopBarWidget(QWidget* parent = nullptr) : QWidget(parent) {
        setBackgroundRole(QPalette::Base);
        setAutoFillBackground(true);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
    }
    
    void updateData(const QVector<NALUInfo>& history) {
        m_history = history;
        update(); 
    }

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
    QPoint m_lastMousePos;
};

} // namespace nccs
