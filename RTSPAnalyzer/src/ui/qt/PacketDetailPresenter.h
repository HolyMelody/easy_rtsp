#pragma once

#include <QJsonObject>
#include <QMap>
#include <QObject>

class QTreeWidget;
class QTextEdit;

namespace nccs {

class ProbeClient;
struct PacketSummary;

class PacketDetailPresenter : public QObject
{
    Q_OBJECT

public:
    explicit PacketDetailPresenter(QObject* parent = nullptr);

    void attachViews(QTreeWidget* protocolTree, QTextEdit* hexView, QTextEdit* probeLogView);
    void setProbeClient(ProbeClient* probeClient);

    void clear();
    void rememberUiBackendFrame(uint64_t uiFrameNumber, uint64_t backendFrameNumber);
    void cacheFromLocalCapture(uint64_t uiFrameNumber, const QJsonObject& detail);
    void cacheFromLocalCaptureBackendId(uint64_t backendFrameNumber, const QJsonObject& detail);
    void handleProbePacketDetail(uint64_t frameNumber, const QString& json);

    void showOrRequestDetail(uint64_t uiFrameId, uint64_t backendFrameId, const PacketSummary* summary = nullptr);
    bool hasCachedDetail(uint64_t frameNumber) const;
    uint64_t backendFrameForUi(uint64_t uiFrameId) const;

private:
    static constexpr int kMaxCacheSize = 5000;

    QJsonObject parseDetailToObject(uint64_t frameNumber, const QString& json, bool* repairedOut);
    void cacheDetailObject(uint64_t frameNumber, const QJsonObject& detail);
    void renderDetailTree(uint64_t frameId, const QString& json);

private:
    QTreeWidget* m_protocolTree = nullptr;
    QTextEdit* m_hexView = nullptr;
    QTextEdit* m_probeLogView = nullptr;
    ProbeClient* m_probeClient = nullptr;
    QMap<uint64_t, QJsonObject> m_tsharkDetailCache;
    QMap<uint64_t, uint64_t> m_uiToBackendFrameMap;
    uint64_t m_lastRequestedDetailFrame = 0;
    uint64_t m_lastRequestedUiFrame = 0;
    uint64_t m_lastRequestedBackendFrame = 0;
};

} // namespace nccs
