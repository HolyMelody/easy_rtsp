#pragma once

#include <QWidget>

namespace nccs {

class JitterWaterLevelWidget : public QWidget {
    Q_OBJECT
public:
    explicit JitterWaterLevelWidget(QWidget* parent = nullptr)
        : QWidget(parent)
    {
        setMinimumHeight(120);
    }

    void updateLevel(double jitterMs, double maxBufferMs = 300.0)
    {
        m_jitterMs = jitterMs;
        m_maxBufferMs = maxBufferMs;
        m_level = qBound(0.0, (m_maxBufferMs - jitterMs) / m_maxBufferMs, 1.0);
        update();
    }

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    double m_level = 1.0;
    double m_jitterMs = 0.0;
    double m_maxBufferMs = 500.0;
};

} // namespace nccs
