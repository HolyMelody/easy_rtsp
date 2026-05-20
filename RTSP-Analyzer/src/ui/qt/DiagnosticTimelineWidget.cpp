#include "DiagnosticTimelineWidget.h"

#include <QComboBox>
#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QSplitter>
#include <QTextBrowser>
#include <QVBoxLayout>
#include <QCryptographicHash>

#include <algorithm>
#include <utility>

namespace nccs {

namespace {

QLabel* makeChip(const QString& text, QWidget* parent)
{
    auto* label = new QLabel(text, parent);
    label->setObjectName("summaryChip");
    label->setMinimumHeight(30);
    label->setAlignment(Qt::AlignCenter);
    label->setStyleSheet(
        "QLabel#summaryChip{background:#F6F7F9;border:1px solid #D7DCE2;"
        "border-radius:6px;padding:5px 10px;color:#1F2937;font-weight:600;}");
    return label;
}

QString normalizedSeverity(QString value)
{
    value = value.trimmed().toLower();
    if (value == "critical") return "critical";
    if (value == "error") return "error";
    if (value == "warning" || value == "warn") return "warning";
    return "info";
}

QString displaySeverity(const QString& value)
{
    const QString normalized = normalizedSeverity(value);
    if (normalized == "critical") return "Critical";
    if (normalized == "error") return "Error";
    if (normalized == "warning") return "Warning";
    return "Info";
}

QString escape(const QString& text)
{
    return text.toHtmlEscaped().replace('\n', "<br>");
}

} // namespace

DiagnosticTimelineWidget::DiagnosticTimelineWidget(QWidget* parent)
    : QWidget(parent)
{
    buildUi();
    clear();
}

void DiagnosticTimelineWidget::setEvents(QVector<DiagnosticEvent> events)
{
    m_events = std::move(events);
    std::sort(m_events.begin(), m_events.end(), [](const DiagnosticEvent& lhs, const DiagnosticEvent& rhs) {
        return lhs.timestampMs < rhs.timestampMs;
    });
    QByteArray signature;
    signature.reserve(m_events.size() * 24);
    for (const auto& event : m_events) {
        signature.append(QByteArray::number(event.timestampMs));
        signature.append(':');
        signature.append(QByteArray::number(event.frameNumber));
        signature.append(':');
        signature.append(QByteArray::number(event.videoFrameNo));
        signature.append(':');
        signature.append(QByteArray::number(event.gopIndex));
        signature.append(':');
        signature.append(event.severity.toUtf8());
        signature.append(':');
        signature.append(event.category.toUtf8());
        signature.append('|');
    }
    const QString nextSignature = QString::fromLatin1(QCryptographicHash::hash(signature, QCryptographicHash::Sha1).toHex());
    if (nextSignature == m_lastSignature) {
        return;
    }
    m_lastSignature = nextSignature;
    rebuild();
}

void DiagnosticTimelineWidget::clear()
{
    m_events.clear();
    m_visibleEvents.clear();
    m_lastSignature.clear();
    if (m_eventList) {
        m_eventList->clear();
    }
    updateSummary(m_visibleEvents);
    showEmptyDetail();
}

void DiagnosticTimelineWidget::buildUi()
{
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(12, 12, 12, 12);
    root->setSpacing(10);

    auto* chips = new QHBoxLayout();
    chips->setSpacing(8);
    m_totalChip = makeChip("Total 0", this);
    m_criticalChip = makeChip("Critical 0", this);
    m_warningChip = makeChip("Warning 0", this);
    m_latestChip = makeChip("Latest -", this);
    m_topCategoryChip = makeChip("Top Category -", this);
    chips->addWidget(m_totalChip);
    chips->addWidget(m_criticalChip);
    chips->addWidget(m_warningChip);
    chips->addWidget(m_latestChip);
    chips->addWidget(m_topCategoryChip, 1);
    root->addLayout(chips);

    auto* filters = new QHBoxLayout();
    filters->setSpacing(8);
    m_categoryFilter = new QComboBox(this);
    m_categoryFilter->addItems({"All", "RTSP", "SDP", "RTP", "GOP", "NALU", "Decoder", "Probe", "AI", "Other"});
    m_severityFilter = new QComboBox(this);
    m_severityFilter->addItems({"All", "Info", "Warning", "Error", "Critical"});
    m_searchInput = new QLineEdit(this);
    m_searchInput->setPlaceholderText("Search title, summary, evidence, recommendation");
    filters->addWidget(new QLabel("Category", this));
    filters->addWidget(m_categoryFilter);
    filters->addWidget(new QLabel("Severity", this));
    filters->addWidget(m_severityFilter);
    filters->addWidget(m_searchInput, 1);
    root->addLayout(filters);

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    m_eventList = new QListWidget(splitter);
    m_eventList->setAlternatingRowColors(true);
    m_eventList->setMinimumWidth(280);
    m_eventList->setStyleSheet("QListWidget::item{padding:8px;border-bottom:1px solid #E5E7EB;}");

    auto* detailFrame = new QFrame(splitter);
    auto* detailLayout = new QVBoxLayout(detailFrame);
    detailLayout->setContentsMargins(0, 0, 0, 0);
    m_emptyState = new QLabel("No abnormal diagnostic events yet for the current session.", detailFrame);
    m_emptyState->setAlignment(Qt::AlignCenter);
    m_emptyState->setStyleSheet("color:#6B7280;font-size:14px;padding:24px;");
    m_detailView = new QTextBrowser(detailFrame);
    m_detailView->setOpenExternalLinks(false);
    m_detailView->setStyleSheet("QTextBrowser{background:#FFFFFF;border:1px solid #D7DCE2;border-radius:6px;padding:10px;}");
    detailLayout->addWidget(m_emptyState);
    detailLayout->addWidget(m_detailView, 1);

    splitter->addWidget(m_eventList);
    splitter->addWidget(detailFrame);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 2);
    root->addWidget(splitter, 1);

    connect(m_categoryFilter, &QComboBox::currentTextChanged, this, [this]() { rebuild(); });
    connect(m_severityFilter, &QComboBox::currentTextChanged, this, [this]() { rebuild(); });
    connect(m_searchInput, &QLineEdit::textChanged, this, [this]() { rebuild(); });
    connect(m_eventList, &QListWidget::currentRowChanged, this, [this](int row) { updateDetail(row); });
}

void DiagnosticTimelineWidget::rebuild()
{
    if (!m_eventList) {
        return;
    }

    m_visibleEvents.clear();
    m_eventList->clear();
    m_eventList->setUpdatesEnabled(false);
    for (const auto& event : m_events) {
        if (!matchesFilters(event)) {
            continue;
        }
        m_visibleEvents.push_back(event);
        const QString itemText = QString("%1  [%2] %3\n%4")
            .arg(eventTimestamp(event), displaySeverity(eventSeverity(event)), eventCategory(event), eventTitle(event));
        auto* item = new QListWidgetItem(itemText, m_eventList);
        item->setToolTip(event.summary);
    }
    m_eventList->setUpdatesEnabled(true);

    updateSummary(m_visibleEvents);
    if (m_visibleEvents.isEmpty()) {
        showEmptyDetail();
    } else {
        m_eventList->setCurrentRow(m_visibleEvents.size() - 1);
    }
}

void DiagnosticTimelineWidget::updateSummary(const QVector<DiagnosticEvent>& visibleEvents)
{
    int critical = 0;
    int warning = 0;
    for (const auto& event : visibleEvents) {
        const QString severity = normalizedSeverity(eventSeverity(event));
        if (severity == "critical") {
            ++critical;
        } else if (severity == "warning") {
            ++warning;
        }
    }

    QString latest = "-";
    if (!visibleEvents.isEmpty()) {
        latest = eventTimestamp(visibleEvents.back());
    }

    QString topCategory = "-";
    int topCount = 0;
    const auto counts = categoryCounts(visibleEvents);
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        if (it.value() > topCount) {
            topCategory = QString("%1 (%2)").arg(it.key()).arg(it.value());
            topCount = it.value();
        }
    }

    m_totalChip->setText(QString("Total %1").arg(visibleEvents.size()));
    m_criticalChip->setText(QString("Critical %1").arg(critical));
    m_warningChip->setText(QString("Warning %1").arg(warning));
    m_latestChip->setText(QString("Latest %1").arg(latest));
    m_topCategoryChip->setText(QString("Top Category %1").arg(topCategory));
}

void DiagnosticTimelineWidget::updateDetail(int row)
{
    if (row < 0 || row >= m_visibleEvents.size()) {
        showEmptyDetail();
        return;
    }

    const auto& event = m_visibleEvents[row];
    m_emptyState->hide();
    m_detailView->show();

    auto value = [](const QString& text) {
        return text.trimmed().isEmpty() ? QString("-") : text.trimmed();
    };
    auto number = [](qint64 v) {
        return v >= 0 ? QString::number(v) : QString("-");
    };

    QString html;
    html += "<h2>" + escape(eventTitle(event)) + "</h2>";
    html += "<table cellspacing='0' cellpadding='5'>";
    html += "<tr><td><b>timestamp</b></td><td>" + escape(eventTimestamp(event)) + "</td></tr>";
    html += "<tr><td><b>category</b></td><td>" + escape(eventCategory(event)) + "</td></tr>";
    html += "<tr><td><b>severity</b></td><td>" + escape(displaySeverity(eventSeverity(event))) + "</td></tr>";
    html += "<tr><td><b>title</b></td><td>" + escape(eventTitle(event)) + "</td></tr>";
    html += "<tr><td><b>summary</b></td><td>" + escape(value(event.summary)) + "</td></tr>";
    html += "<tr><td><b>evidence</b></td><td>" + escape(value(event.evidence)) + "</td></tr>";
    html += "<tr><td><b>source</b></td><td>" + escape(value(event.source)) + "</td></tr>";
    html += "<tr><td><b>frameNumber</b></td><td>" + number(event.frameNumber) + "</td></tr>";
    html += "<tr><td><b>videoFrameNo</b></td><td>" + number(event.videoFrameNo) + "</td></tr>";
    html += "<tr><td><b>gopIndex</b></td><td>" + number(event.gopIndex) + "</td></tr>";
    html += "<tr><td><b>protocol</b></td><td>" + escape(value(event.protocol)) + "</td></tr>";
    html += "<tr><td><b>recommendation</b></td><td>" + escape(value(event.recommendation)) + "</td></tr>";
    html += "</table>";
    html += "<h3>Raw JSON Summary</h3><pre style='white-space:pre-wrap;background:#F6F7F9;border:1px solid #E5E7EB;padding:8px;'>";
    html += escape(rawJsonSummary(event));
    html += "</pre>";
    m_detailView->setHtml(html);
}

void DiagnosticTimelineWidget::showEmptyDetail()
{
    if (!m_emptyState || !m_detailView) {
        return;
    }
    const QString text = m_events.isEmpty()
        ? "No abnormal diagnostic events yet for the current session."
        : "No diagnostic events match the current filters.";
    m_emptyState->setText(text);
    m_emptyState->show();
    m_detailView->clear();
    m_detailView->hide();
}

bool DiagnosticTimelineWidget::matchesFilters(const DiagnosticEvent& event) const
{
    const QString category = m_categoryFilter ? m_categoryFilter->currentText() : QString("All");
    if (category != "All" && eventCategory(event).compare(category, Qt::CaseInsensitive) != 0) {
        return false;
    }

    const QString severity = m_severityFilter ? m_severityFilter->currentText() : QString("All");
    if (severity != "All" && displaySeverity(eventSeverity(event)) != severity) {
        return false;
    }

    const QString needle = m_searchInput ? m_searchInput->text().trimmed() : QString();
    if (needle.isEmpty()) {
        return true;
    }

    const QString haystack = QString("%1\n%2\n%3\n%4")
        .arg(eventTitle(event), event.summary, event.evidence, event.recommendation);
    return haystack.contains(needle, Qt::CaseInsensitive);
}

QString DiagnosticTimelineWidget::eventCategory(const DiagnosticEvent& event) const
{
    QString category = event.category.trimmed();
    if (category.isEmpty()) {
        category = event.type.section('_', 0, 0).trimmed();
    }
    const QString upper = category.toUpper();
    if (upper == "RTSP" || upper == "SDP" || upper == "RTP" || upper == "GOP"
        || upper == "NALU" || upper == "AI") {
        return upper;
    }
    if (upper == "DECODER") return "Decoder";
    if (upper == "PROBE") return "Probe";
    return "Other";
}

QString DiagnosticTimelineWidget::eventTitle(const DiagnosticEvent& event) const
{
    if (!event.title.trimmed().isEmpty()) {
        return event.title.trimmed();
    }
    if (!event.type.trimmed().isEmpty()) {
        return event.type.trimmed();
    }
    return "Diagnostic Event";
}

QString DiagnosticTimelineWidget::eventSeverity(const DiagnosticEvent& event) const
{
    return event.severity.trimmed().isEmpty() ? QString("info") : event.severity;
}

QString DiagnosticTimelineWidget::eventTimestamp(const DiagnosticEvent& event) const
{
    if (event.timestampMs <= 0) {
        return "-";
    }
    return QDateTime::fromMSecsSinceEpoch(event.timestampMs).toString("yyyy-MM-dd HH:mm:ss.zzz");
}

QString DiagnosticTimelineWidget::rawJsonSummary(const DiagnosticEvent& event) const
{
    QJsonObject raw;
    raw["timestampMs"] = QString::number(event.timestampMs);
    raw["type"] = event.type;
    raw["category"] = eventCategory(event);
    raw["source"] = event.source;
    raw["title"] = eventTitle(event);
    raw["summary"] = event.summary;
    raw["severity"] = eventSeverity(event);
    raw["evidence"] = event.evidence;
    raw["recommendation"] = event.recommendation;
    raw["frameNumber"] = QString::number(event.frameNumber);
    raw["videoFrameNo"] = QString::number(event.videoFrameNo);
    raw["gopIndex"] = QString::number(event.gopIndex);
    raw["protocol"] = event.protocol;
    for (auto it = event.rawFields.cbegin(); it != event.rawFields.cend(); ++it) {
        raw[it.key()] = it.value();
    }
    return QString::fromUtf8(QJsonDocument(raw).toJson(QJsonDocument::Indented));
}

QMap<QString, int> DiagnosticTimelineWidget::categoryCounts(const QVector<DiagnosticEvent>& events) const
{
    QMap<QString, int> counts;
    for (const auto& event : events) {
        counts[eventCategory(event)] += 1;
    }
    return counts;
}

} // namespace nccs
