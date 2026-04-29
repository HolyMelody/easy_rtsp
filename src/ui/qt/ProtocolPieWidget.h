#pragma once

#include <QWidget>
#include <QMap>
#include <QString>
#include <QVBoxLayout>
#include <QScrollArea>
#include <QLabel>
#include <QVector>
#include <QColor>

namespace nccs {

class ProtocolPieWidget : public QWidget
{
    Q_OBJECT

public:
    explicit ProtocolPieWidget(QWidget* parent = nullptr);
    ~ProtocolPieWidget() override;

    void setData(const QMap<QString, double>& protocolData);
    void clear();

    static const QColor s_largePalette[];

protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    void setupUi();
    void updateLegend();
    QColor getColorForProtocol(const QString& protocol);

    struct Slice {
        QString label;
        int count;
        QColor color;
    };

    QWidget* m_legendContainer;
    QVBoxLayout* m_legendLayout;
    QScrollArea* m_scrollArea;
    
    QVector<Slice> m_slices;
    QStringList m_extraOrder;
    int m_total = 0;
    int m_hoveredIndex = -1;
};

} // namespace nccs
