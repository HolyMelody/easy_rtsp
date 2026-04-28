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

private:
    struct Slice {
        QString label;
        int count;
        QColor color;
    };

    QVector<Slice> m_slices;
    QStringList m_extraOrder;
    int m_total = 0;

    static const QColor s_colors[];
};

} // namespace nccs
