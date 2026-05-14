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

    while (tabs->count() > 0) {
        QWidget* page = tabs->widget(0);
        tabs->removeTab(0);
        if (page) {
            page->hide();
        }
    }

    for (const auto& info : orderedInfos) {
        if (!info.widget) {
            continue;
        }
        bool shouldBeVisible = info.isStatic || info.controllerChecked;
        if (shouldBeVisible) {
            tabs->addTab(info.widget, info.name);
            info.widget->show();
        } else {
            info.widget->hide();
        }
    }

    tabs->blockSignals(false);
}

} // namespace nccs
