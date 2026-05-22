#pragma once

#include <QMap>
#include <QVector>
#include <QWidget>

#include "analysis/RTSPDataModels.h"

class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QListWidgetItem;
class QTextBrowser;

namespace nccs {

class DiagnosticTimelineWidget : public QWidget
{
public:
    explicit DiagnosticTimelineWidget(QWidget* parent = nullptr);

    void setEvents(QVector<DiagnosticEvent> events);
    void clear();

private:
    void buildUi();
    void rebuild();
    void updateSummary(const QVector<DiagnosticEvent>& visibleEvents);
    void updateDetail(int row);
    void showEmptyDetail();
    bool matchesFilters(const DiagnosticEvent& event) const;
    QString eventCategory(const DiagnosticEvent& event) const;
    QString eventTitle(const DiagnosticEvent& event) const;
    QString eventSeverity(const DiagnosticEvent& event) const;
    QString eventTimestamp(const DiagnosticEvent& event) const;
    QString rawJsonSummary(const DiagnosticEvent& event) const;
    QMap<QString, int> categoryCounts(const QVector<DiagnosticEvent>& events) const;

    QLabel* m_totalChip = nullptr;
    QLabel* m_criticalChip = nullptr;
    QLabel* m_warningChip = nullptr;
    QLabel* m_latestChip = nullptr;
    QLabel* m_topCategoryChip = nullptr;
    QComboBox* m_categoryFilter = nullptr;
    QComboBox* m_severityFilter = nullptr;
    QLineEdit* m_searchInput = nullptr;
    QListWidget* m_eventList = nullptr;
    QTextBrowser* m_detailView = nullptr;
    QLabel* m_emptyState = nullptr;

    QVector<DiagnosticEvent> m_events;
    QVector<DiagnosticEvent> m_visibleEvents;
    QString m_lastSignature;
};

} // namespace nccs
