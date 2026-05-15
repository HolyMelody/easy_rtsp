#pragma once

#include <QString>
#include <QStringList>
#include <QMap>

namespace nccs {

class TSharkInterfaceResolver {
public:
    void setTSharkPath(const QString& path);
    QString detectInterfaceForHost(const QString& hostIp);
    void cacheInterfaceList();
    QStringList getInterfaceList() const { return m_interfaceList; }

private:
    QString m_tsharkPath;
    QStringList m_interfaceList;
    QMap<QString, QString> m_ifaceMacToIndex;
};

} // namespace nccs
