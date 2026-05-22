#pragma once

#include <QTabWidget>
#include <QVector>

namespace nccs {

struct SimpleTabInfo {
    QWidget* widget = nullptr;
    QString name;
    int priority = 0;
    bool isStatic = false;
    bool controllerChecked = false;
};

void updateTabVisibility(QTabWidget* tabs, const QVector<SimpleTabInfo>& infos);

} // namespace nccs
