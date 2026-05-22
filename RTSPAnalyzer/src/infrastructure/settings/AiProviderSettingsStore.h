#pragma once

#include <QVariantList>

namespace nccs {

class AiProviderSettingsStore
{
public:
    static QVariantList load();
    static bool save(const QVariantList& configs);
};

} // namespace nccs
