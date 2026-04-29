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
    void addRecord(const SignalingRecord& record);
    void clear();

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QVector<SignalingRecord> m_records;
};

} // namespace nccs
