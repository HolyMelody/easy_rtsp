#pragma once

#include <QWidget>
#include <QVector>
#include <QScrollBar>
#include <QMouseEvent>
#include <QWheelEvent>
#include "analysis/RTSPDataModels.h"

namespace nccs {

class NativeFlowWidget : public QWidget {
    Q_OBJECT

public:
    explicit NativeFlowWidget(QWidget* parent = nullptr);
    
    void addRecord(const SignalingRecord& record);
    void setRecords(const QVector<SignalingRecord>& records);
    void addPacketSummary(const PacketSummary& packet);
    void clear();

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    void updateScrollRange();
    
    struct VisualRecord {
        qint64 timestampMs;
        QString direction; // "C->S" or "S->C"
        QString label;
        bool isSignaling;
        QColor color;
    };

    QVector<VisualRecord> m_visualRecords;
    QScrollBar* m_vScrollBar;
    
    // Layout constants
    const int m_laneMargin = 80;
    const int m_rowHeight = 40;
    const int m_headerHeight = 50;
    
    // UI Colors
    const QColor m_clientColor = QColor("#0078D4");
    const QColor m_serverColor = QColor("#107C10");
    const QColor m_lineColor = QColor("#CCCCCC");
    const QColor m_bgColor = QColor("#FFFFFF");
};

} // namespace nccs
