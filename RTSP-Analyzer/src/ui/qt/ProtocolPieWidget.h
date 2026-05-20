#pragma once

#include <QWidget>
#include <QMap>

namespace nccs {

class ProtocolPieWidget : public QWidget {
    Q_OBJECT

public:
    explicit ProtocolPieWidget(QWidget* parent = nullptr);

    void setData(const QMap<QString, double>& distribution);
    void clear();

protected:
    void paintEvent(QPaintEvent* event) override;

protected:
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    int m_hoveredIndex = -1; // 褰撳墠榧犳爣鎮仠鐨勫崗璁储寮?
    struct Slice {
        QString label;
        int count;
        QColor color;
    };

    QVector<Slice> m_slices;
    QMap<QString, double> m_lastDistribution;
    QString m_lastDistributionKey;
    QStringList m_extraOrder;
    int m_total = 0;

    static const QColor s_colors[];
};

} // namespace nccs
