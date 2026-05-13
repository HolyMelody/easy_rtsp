#include "TabVisibilityUpdater.h"
#include <QTabWidget>

namespace nccs {

void updateTabVisibility(QTabWidget* tabs, const QVector<SimpleTabInfo>& infos)
{
    if (!tabs) return;
    tabs->blockSignals(true);

    for (const auto& info : infos) {
        bool shouldBeVisible = info.isStatic || info.controllerChecked;
        int currentIndex = -1;
        for (int i = 0; i < tabs->count(); ++i) {
            if (tabs->widget(i) == info.widget) {
                currentIndex = i;
                break;
            }
        }

        if (shouldBeVisible && currentIndex == -1) {
            // find insert index by priority
            int targetIndex = tabs->count();
            int idx = 0;
            for (; idx < tabs->count(); ++idx) {
                QWidget* w = tabs->widget(idx);
                // cannot determine priority of existing widgets here; append
            }
            tabs->insertTab(targetIndex, info.widget, info.name);
        } else if (!shouldBeVisible && currentIndex != -1) {
            tabs->removeTab(currentIndex);
        }
    }

    tabs->blockSignals(false);
}

} // namespace nccs
