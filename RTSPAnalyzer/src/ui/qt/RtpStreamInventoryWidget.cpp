#include "RtpStreamInventoryWidget.h"

#include <QApplication>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QEvent>
#include <QHeaderView>
#include <QMenu>
#include <QKeyEvent>
#include <QKeySequence>
#include <QVBoxLayout>
#include <QCryptographicHash>

namespace nccs {

namespace {

QString naIfEmpty(const QString& value)
{
    return value.trimmed().isEmpty() ? QString("N/A") : value;
}

} // namespace

RtpStreamInventoryWidget::RtpStreamInventoryWidget(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 12, 12, 12);
    layout->setSpacing(10);

    m_emptyLabel = new QLabel("No RTP stream inventory is available yet.", this);
    m_emptyLabel->setStyleSheet("color:#6B7280;font-size:13px;");
    m_emptyLabel->setWordWrap(true);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(14);
    m_table->setHorizontalHeaderLabels({
        "SSRC", "Payload Type", "Codec", "Clock Rate", "Src Endpoint", "Dst Endpoint",
        "Packet Count", "Seq Range", "RTP Timestamp Range", "Loss Count", "Loss Ratio",
        "Jitter", "Bitrate", "First / Last Seen"
    });
    m_table->setAlternatingRowColors(true);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->verticalHeader()->setVisible(false);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->setWordWrap(true);
    m_table->viewport()->installEventFilter(this);
    m_table->setVisible(false);

    layout->addWidget(m_emptyLabel);
    layout->addWidget(m_table, 1);
}

void RtpStreamInventoryWidget::setEmptyStateText(const QString& text)
{
    if (m_emptyLabel) {
        m_emptyLabel->setText(text);
    }
}

bool RtpStreamInventoryWidget::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_table->viewport()) {
        if (event->type() == QEvent::KeyPress) {
            auto* keyEvent = static_cast<QKeyEvent*>(event);
            if (keyEvent->matches(QKeySequence::Copy)) {
                copySelectedRows();
                return true;
            }
        } else if (event->type() == QEvent::ContextMenu) {
            auto* contextEvent = static_cast<QContextMenuEvent*>(event);
            QMenu menu(this);
            QAction* copyAction = menu.addAction("Copy Selected Rows");
            copyAction->setEnabled(!m_table->selectionModel()->selectedRows().isEmpty());
            connect(copyAction, &QAction::triggered, this, &RtpStreamInventoryWidget::copySelectedRows);
            menu.exec(contextEvent->globalPos());
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

QString RtpStreamInventoryWidget::rowText(int row) const
{
    QStringList values;
    values.reserve(m_table ? m_table->columnCount() : 0);
    for (int col = 0; m_table && col < m_table->columnCount(); ++col) {
        const auto* item = m_table->item(row, col);
        values.append(item ? item->text().trimmed() : QString());
    }
    return values.join('\t');
}

void RtpStreamInventoryWidget::copySelectedRows()
{
    if (!m_table || !m_table->selectionModel()) {
        return;
    }

    const QModelIndexList rows = m_table->selectionModel()->selectedRows();
    if (rows.isEmpty()) {
        return;
    }

    QVector<int> sortedRows;
    sortedRows.reserve(rows.size());
    for (const auto& index : rows) {
        sortedRows.append(index.row());
    }
    std::sort(sortedRows.begin(), sortedRows.end());

    QStringList output;
    output.reserve(sortedRows.size());
    for (int row : sortedRows) {
        output.append(rowText(row));
    }
    QApplication::clipboard()->setText(output.join('\n'));
}

QString RtpStreamInventoryWidget::formatInt(int value) const
{
    return value < 0 ? QString("N/A") : QString::number(value);
}

QString RtpStreamInventoryWidget::formatU64(quint64 value) const
{
    return value == 0 ? QString("N/A") : QString::number(value);
}

QString RtpStreamInventoryWidget::formatDouble(double value, int decimals) const
{
    return value < 0.0 ? QString("N/A") : QString::number(value, 'f', decimals);
}

QString RtpStreamInventoryWidget::formatTimestamp(qint64 value) const
{
    return value <= 0 ? QString("N/A") : QString::number(value);
}

QString RtpStreamInventoryWidget::formatSeqRange(const RtpStreamInfo& stream) const
{
    if (stream.firstSeq < 0 || stream.lastSeq < 0) {
        return "N/A";
    }
    return QString("%1 - %2").arg(stream.firstSeq).arg(stream.lastSeq);
}

QString RtpStreamInventoryWidget::formatTimestampRange(const RtpStreamInfo& stream) const
{
    if (stream.firstTimestamp == 0 || stream.lastTimestamp == 0) {
        return "N/A";
    }
    return QString("%1 - %2").arg(stream.firstTimestamp).arg(stream.lastTimestamp);
}

QString RtpStreamInventoryWidget::formatMaybe(const QString& value) const
{
    return naIfEmpty(value);
}

void RtpStreamInventoryWidget::setStreams(const QVector<RtpStreamInfo>& streams)
{
    if (!m_table || !m_emptyLabel) {
        return;
    }

    QByteArray signature;
    signature.reserve(streams.size() * 48);
    for (const auto& stream : streams) {
        signature.append(stream.streamId.toUtf8());
        signature.append(':');
        signature.append(QByteArray::number(stream.packetCount));
        signature.append(':');
        signature.append(QByteArray::number(stream.lossCount));
        signature.append(':');
        signature.append(QByteArray::number(stream.jitterMs, 'f', 3));
        signature.append(':');
        signature.append(QByteArray::number(stream.bitrateKbps, 'f', 3));
        signature.append(':');
        signature.append(QByteArray::number(stream.firstSeq));
        signature.append(':');
        signature.append(QByteArray::number(stream.lastSeq));
        signature.append('|');
    }
    const QString nextSignature = QString::fromLatin1(QCryptographicHash::hash(signature, QCryptographicHash::Sha1).toHex());
    if (nextSignature == m_lastSignature) {
        return;
    }
    m_lastSignature = nextSignature;

    const bool hasData = !streams.isEmpty();
    m_table->setVisible(hasData);
    m_emptyLabel->setVisible(!hasData);
    if (!hasData) {
        m_table->setRowCount(0);
        m_streamIdToRow.clear();
        return;
    }

    m_table->setUpdatesEnabled(false);
    m_table->setSortingEnabled(false);

    // 构建新的 streamId -> row 映射
    QMap<QString, int> newStreamIdToRow;
    for (int i = 0; i < streams.size(); ++i) {
        newStreamIdToRow[streams[i].streamId] = i;
    }

    // 检测删除的流
    QVector<int> rowsToDelete;
    for (auto it = m_streamIdToRow.begin(); it != m_streamIdToRow.end(); ++it) {
        if (!newStreamIdToRow.contains(it.key())) {
            rowsToDelete.append(it.value());
        }
    }
    // 从后往前删除，避免索引变化
    std::sort(rowsToDelete.rbegin(), rowsToDelete.rend());
    for (int row : rowsToDelete) {
        m_table->removeRow(row);
    }

    // 设置新的行数
    m_table->setRowCount(streams.size());

    // 更新或新增行
    for (int row = 0; row < streams.size(); ++row) {
        const RtpStreamInfo& stream = streams.at(row);
        const QString lossRatio = stream.packetCount > 0
            ? QString::number(stream.lossRatio, 'f', 2) + "%"
            : QString("N/A");
        const QString jitter = stream.hasJitter ? QString::number(stream.jitterMs, 'f', 2) : QString("N/A");
        const QString bitrate = stream.hasBitrate ? QString::number(stream.bitrateKbps, 'f', 2) : QString("N/A");
        const QString seen = QString("%1 / %2").arg(formatTimestamp(stream.firstSeenMs), formatTimestamp(stream.lastSeenMs));

        const QStringList values = {
            formatMaybe(stream.ssrc),
            formatInt(stream.payloadType),
            formatMaybe(stream.codec),
            formatInt(stream.clockRate),
            formatMaybe(stream.srcEndpoint),
            formatMaybe(stream.dstEndpoint),
            formatU64(stream.packetCount),
            formatSeqRange(stream),
            formatTimestampRange(stream),
            formatU64(stream.lossCount),
            lossRatio,
            jitter,
            bitrate,
            seen
        };

        for (int col = 0; col < values.size(); ++col) {
            QTableWidgetItem* item = m_table->item(row, col);
            if (!item) {
                item = new QTableWidgetItem();
                item->setTextAlignment(Qt::AlignCenter);
                m_table->setItem(row, col, item);
            }
            item->setText(values.at(col));
        }
    }

    m_streamIdToRow = newStreamIdToRow;
    m_table->setSortingEnabled(true);
    m_table->setUpdatesEnabled(true);
}

} // namespace nccs
