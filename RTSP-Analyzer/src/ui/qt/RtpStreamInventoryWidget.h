#pragma once

#include <QWidget>
#include <QTableWidget>
#include <QLabel>
#include <QVector>

#include "analysis/RTSPDataModels.h"

namespace nccs {

class RtpStreamInventoryWidget : public QWidget
{
    Q_OBJECT

public:
    explicit RtpStreamInventoryWidget(QWidget* parent = nullptr);

    void setStreams(const QVector<RtpStreamInfo>& streams);
    void setEmptyStateText(const QString& text);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void copySelectedRows();
    QString rowText(int row) const;

    QString formatInt(int value) const;
    QString formatU64(quint64 value) const;
    QString formatDouble(double value, int decimals = 2) const;
    QString formatTimestamp(qint64 value) const;
    QString formatSeqRange(const RtpStreamInfo& stream) const;
    QString formatTimestampRange(const RtpStreamInfo& stream) const;
    QString formatMaybe(const QString& value) const;

    QTableWidget* m_table = nullptr;
    QLabel* m_emptyLabel = nullptr;
    QString m_lastSignature;
    QMap<QString, int> m_streamIdToRow;  // streamId -> row index mapping
};

} // namespace nccs
