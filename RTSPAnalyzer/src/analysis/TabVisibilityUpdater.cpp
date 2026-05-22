#include "TabVisibilityUpdater.h"
#include <QTabWidget>
#include <algorithm>

namespace nccs {

void updateTabVisibility(QTabWidget* tabs, const QVector<SimpleTabInfo>& infos)
{
    if (!tabs) return;
    tabs->blockSignals(true);

    QVector<SimpleTabInfo> orderedInfos = infos;
    std::sort(orderedInfos.begin(), orderedInfos.end(), [](const SimpleTabInfo& lhs, const SimpleTabInfo& rhs) {
        return lhs.priority < rhs.priority;
    });

    QWidget* currentWidget = tabs->currentWidget();
    QVector<QWidget*> targetOrder;
    targetOrder.reserve(orderedInfos.size());
    for (const auto& info : orderedInfos) {
        if (!info.widget) {
            continue;
        }
        if (info.isStatic || info.controllerChecked) {
            targetOrder.append(info.widget);
        }
    }

    for (int i = tabs->count() - 1; i >= 0; --i) {
        QWidget* page = tabs->widget(i);
        if (!targetOrder.contains(page)) {
            tabs->removeTab(i);
            if (page) {
                page->hide();
            }
        }
    }

    for (int targetIndex = 0; targetIndex < targetOrder.size(); ++targetIndex) {
        QWidget* widget = targetOrder.at(targetIndex);
        const int currentIndex = tabs->indexOf(widget);
        QString title;
        for (const auto& info : orderedInfos) {
            if (info.widget == widget) {
                title = info.name;
                break;
            }
        }

        if (currentIndex < 0) {
            tabs->insertTab(targetIndex, widget, title);
        } else {
            if (currentIndex != targetIndex) {
                tabs->removeTab(currentIndex);
                tabs->insertTab(targetIndex, widget, title);
            } else {
                tabs->setTabText(currentIndex, title);
            }
        }
        widget->show();
    }

    if (currentWidget) {
        const int index = tabs->indexOf(currentWidget);
        if (index >= 0) {
            tabs->setCurrentIndex(index);
        } else if (tabs->count() > 0) {
            tabs->setCurrentIndex(0);
        }
    } else if (tabs->count() > 0) {
        tabs->setCurrentIndex(0);
    }

    tabs->blockSignals(false);
}

} // namespace nccs
