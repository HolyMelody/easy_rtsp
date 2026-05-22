#include "infrastructure/settings/AiProviderSettingsStore.h"

#include <QSettings>
#include <QVariantMap>

namespace nccs {

namespace {

const char* kOrg = "NCCS";
const char* kApp = "RTSPAnalyzer";
const char* kKey = "ai/providers";

QVariantMap normalizeOne(const QVariantMap& in)
{
    QVariantMap out;
    out["provider"] = in.value("provider").toString().trimmed();
    out["base_url"] = in.value("base_url").toString().trimmed();
    out["model"] = in.value("model").toString().trimmed();
    out["api_key"] = in.value("api_key").toString();
    out["timeout_ms"] = qMax(1000, in.value("timeout_ms").toInt());
    out["temperature"] = in.value("temperature").toString().trimmed();
    const int mt = in.value("max_tokens").toInt();
    out["max_tokens"] = mt > 0 ? mt : 16384;
    if (out.value("provider").toString().isEmpty()) {
        out["provider"] = "default";
    }
    return out;
}

} // namespace

QVariantList AiProviderSettingsStore::load()
{
    QSettings settings(kOrg, kApp);
    const QVariant raw = settings.value(QString::fromLatin1(kKey));
    const QVariantList list = raw.toList();
    QVariantList out;
    out.reserve(list.size());
    for (const QVariant& item : list) {
        out.push_back(normalizeOne(item.toMap()));
    }
    return out;
}

bool AiProviderSettingsStore::save(const QVariantList& configs)
{
    QVariantList normalized;
    normalized.reserve(configs.size());
    for (const QVariant& item : configs) {
        normalized.push_back(normalizeOne(item.toMap()));
    }
    QSettings settings(kOrg, kApp);
    settings.setValue(QString::fromLatin1(kKey), normalized);
    settings.sync();
    return settings.status() == QSettings::NoError;
}

} // namespace nccs
