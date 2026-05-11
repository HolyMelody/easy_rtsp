#pragma once

#include <QWidget>
#include <QVector>
#include "analysis/RTSPDataModels.h"

namespace nccs {

class SequenceDiagramWidget : public QWidget
{
    Q_OBJECT

public:
    explicit SequenceDiagramWidget(QWidget* parent = nullptr);

    void setRecords(const QVector<SignalingRecord>& records);
    void clear();

    void onHideKeepAliveToggled(bool hide);

signals:
    void recordSelected(const nccs::SignalingRecord& record);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    struct ClickArea {
        QRect rect;
        int recordIndex;
    };
    QVector<ClickArea> m_clickAreas;
    QVector<SignalingRecord> m_records;
    bool m_hideKeepAlive = false;
};

} // namespace nccs
