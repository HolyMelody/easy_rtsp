/****************************************************************************
** Meta object code from reading C++ file 'RTSPAnalysisPage.h'
**
** Created by: The Qt Meta Object Compiler version 69 (Qt 6.11.0)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include "../../../src/ui/qt/RTSPAnalysisPage.h"
#include <QtGui/qtextcursor.h>
#include <QtCore/qmetatype.h>

#include <QtCore/qtmochelpers.h>

#include <memory>


#include <QtCore/qxptype_traits.h>
#if !defined(Q_MOC_OUTPUT_REVISION)
#error "The header file 'RTSPAnalysisPage.h' doesn't include <QObject>."
#elif Q_MOC_OUTPUT_REVISION != 69
#error "This file was generated using the moc from 6.11.0. It"
#error "cannot be used with the include files from this version of Qt."
#error "(The moc has changed too much.)"
#endif

#ifndef Q_CONSTINIT
#define Q_CONSTINIT
#endif

QT_WARNING_PUSH
QT_WARNING_DISABLE_DEPRECATED
QT_WARNING_DISABLE_GCC("-Wuseless-cast")
namespace {
struct qt_meta_tag_ZN4nccs16RTSPAnalysisPageE_t {};
} // unnamed namespace

template <> constexpr inline auto nccs::RTSPAnalysisPage::qt_create_metaobjectdata<qt_meta_tag_ZN4nccs16RTSPAnalysisPageE_t>()
{
    namespace QMC = QtMocConstants;
    QtMocHelpers::StringRefStorage qt_stringData {
        "nccs::RTSPAnalysisPage",
        "onPlayClicked",
        "",
        "onPauseClicked",
        "onExportJson",
        "onExportMarkdown",
        "onRefreshEnvironment",
        "onNaluAutoScrollToggled",
        "onNaluTabChanged",
        "index",
        "onToggleProbeLinkage",
        "enabled",
        "onProbeCommandRequested",
        "updateRefreshCountdown",
        "onAiSaveConfig",
        "onAiDeleteConfig",
        "onAiProviderSelectionChanged",
        "onAiTestConnection",
        "onAiTestToolCall",
        "onAiRefreshModels",
        "onAiRunAnalysis",
        "onAiExportContext",
        "onAiCopyContext",
        "onAiExportChatHistory",
        "onAiNewChat",
        "onAiClearChatHistory",
        "onAiToggleImmersiveChat",
        "onRtspHistorySelected",
        "onRtspHistoryClearRequested",
        "onSignalingRecordCaptured",
        "SignalingRecord",
        "record",
        "onSignalingRecordSelected",
        "onAnomalyDetected",
        "type",
        "description",
        "onSdpParsed",
        "SDPInfo",
        "sdpInfo",
        "onRtpStatsUpdated",
        "RTPStats",
        "stats",
        "onNaluCaptured",
        "NALUInfo",
        "info",
        "onGopMetricsUpdated",
        "nccs::GOPMetrics",
        "metrics",
        "onMetadataReady",
        "channelId",
        "nccs::StreamMetadata",
        "metadata",
        "onConnectionStatusChanged",
        "status",
        "onErrorOccurred",
        "error",
        "onAudioVideoSyncUpdated",
        "nccs::AudioVideoSyncMetrics",
        "onNaluBatchTimeout",
        "checkNaluAutoScrollState",
        "updateGopBar",
        "onProbeSummaryReceived",
        "nccs::ProbeSummary",
        "summary",
        "onProbeConnectionChanged",
        "connected",
        "onProbeLogMessage",
        "msg",
        "onExpertRowChanged",
        "QModelIndex",
        "current",
        "previous",
        "onLogFileTailTimeout",
        "updateProtocolPie",
        "buildProtocolDistribution",
        "QMap<QString,double>",
        "maxWindow",
        "filterSrc",
        "filterDst",
        "filterProto",
        "onGopSelected",
        "nccs::GopSummaryItem",
        "gop",
        "onGopViewModeChanged",
        "groupView"
    };

    QtMocHelpers::UintData qt_methods {
        // Slot 'onPlayClicked'
        QtMocHelpers::SlotData<void()>(1, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onPauseClicked'
        QtMocHelpers::SlotData<void()>(3, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onExportJson'
        QtMocHelpers::SlotData<void()>(4, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onExportMarkdown'
        QtMocHelpers::SlotData<void()>(5, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onRefreshEnvironment'
        QtMocHelpers::SlotData<void()>(6, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onNaluAutoScrollToggled'
        QtMocHelpers::SlotData<void()>(7, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onNaluTabChanged'
        QtMocHelpers::SlotData<void(int)>(8, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { QMetaType::Int, 9 },
        }}),
        // Slot 'onToggleProbeLinkage'
        QtMocHelpers::SlotData<void(bool)>(10, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { QMetaType::Bool, 11 },
        }}),
        // Slot 'onProbeCommandRequested'
        QtMocHelpers::SlotData<void()>(12, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'updateRefreshCountdown'
        QtMocHelpers::SlotData<void()>(13, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onAiSaveConfig'
        QtMocHelpers::SlotData<void()>(14, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onAiDeleteConfig'
        QtMocHelpers::SlotData<void()>(15, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onAiProviderSelectionChanged'
        QtMocHelpers::SlotData<void(int)>(16, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { QMetaType::Int, 9 },
        }}),
        // Slot 'onAiTestConnection'
        QtMocHelpers::SlotData<void()>(17, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onAiTestToolCall'
        QtMocHelpers::SlotData<void()>(18, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onAiRefreshModels'
        QtMocHelpers::SlotData<void()>(19, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onAiRunAnalysis'
        QtMocHelpers::SlotData<void()>(20, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onAiExportContext'
        QtMocHelpers::SlotData<void()>(21, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onAiCopyContext'
        QtMocHelpers::SlotData<void()>(22, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onAiExportChatHistory'
        QtMocHelpers::SlotData<void()>(23, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onAiNewChat'
        QtMocHelpers::SlotData<void()>(24, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onAiClearChatHistory'
        QtMocHelpers::SlotData<void()>(25, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onAiToggleImmersiveChat'
        QtMocHelpers::SlotData<void()>(26, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onRtspHistorySelected'
        QtMocHelpers::SlotData<void(int)>(27, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { QMetaType::Int, 9 },
        }}),
        // Slot 'onRtspHistoryClearRequested'
        QtMocHelpers::SlotData<void()>(28, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onSignalingRecordCaptured'
        QtMocHelpers::SlotData<void(const SignalingRecord &)>(29, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { 0x80000000 | 30, 31 },
        }}),
        // Slot 'onSignalingRecordSelected'
        QtMocHelpers::SlotData<void(const SignalingRecord &)>(32, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { 0x80000000 | 30, 31 },
        }}),
        // Slot 'onAnomalyDetected'
        QtMocHelpers::SlotData<void(const QString &, const QString &)>(33, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { QMetaType::QString, 34 }, { QMetaType::QString, 35 },
        }}),
        // Slot 'onSdpParsed'
        QtMocHelpers::SlotData<void(const SDPInfo &)>(36, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { 0x80000000 | 37, 38 },
        }}),
        // Slot 'onRtpStatsUpdated'
        QtMocHelpers::SlotData<void(const RTPStats &)>(39, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { 0x80000000 | 40, 41 },
        }}),
        // Slot 'onNaluCaptured'
        QtMocHelpers::SlotData<void(const NALUInfo &)>(42, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { 0x80000000 | 43, 44 },
        }}),
        // Slot 'onGopMetricsUpdated'
        QtMocHelpers::SlotData<void(const nccs::GOPMetrics &)>(45, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { 0x80000000 | 46, 47 },
        }}),
        // Slot 'onMetadataReady'
        QtMocHelpers::SlotData<void(int, const nccs::StreamMetadata &)>(48, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { QMetaType::Int, 49 }, { 0x80000000 | 50, 51 },
        }}),
        // Slot 'onConnectionStatusChanged'
        QtMocHelpers::SlotData<void(const QString &)>(52, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { QMetaType::QString, 53 },
        }}),
        // Slot 'onErrorOccurred'
        QtMocHelpers::SlotData<void(const QString &)>(54, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { QMetaType::QString, 55 },
        }}),
        // Slot 'onAudioVideoSyncUpdated'
        QtMocHelpers::SlotData<void(const nccs::AudioVideoSyncMetrics &)>(56, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { 0x80000000 | 57, 47 },
        }}),
        // Slot 'onNaluBatchTimeout'
        QtMocHelpers::SlotData<void()>(58, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'checkNaluAutoScrollState'
        QtMocHelpers::SlotData<void()>(59, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'updateGopBar'
        QtMocHelpers::SlotData<void()>(60, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onProbeSummaryReceived'
        QtMocHelpers::SlotData<void(const nccs::ProbeSummary &)>(61, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { 0x80000000 | 62, 63 },
        }}),
        // Slot 'onProbeConnectionChanged'
        QtMocHelpers::SlotData<void(bool)>(64, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { QMetaType::Bool, 65 },
        }}),
        // Slot 'onProbeLogMessage'
        QtMocHelpers::SlotData<void(const QString &, const QString &)>(66, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { QMetaType::QString, 67 }, { QMetaType::QString, 34 },
        }}),
        // Slot 'onExpertRowChanged'
        QtMocHelpers::SlotData<void(const QModelIndex &, const QModelIndex &)>(68, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { 0x80000000 | 69, 70 }, { 0x80000000 | 69, 71 },
        }}),
        // Slot 'onLogFileTailTimeout'
        QtMocHelpers::SlotData<void()>(72, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'updateProtocolPie'
        QtMocHelpers::SlotData<void()>(73, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'buildProtocolDistribution'
        QtMocHelpers::SlotData<QMap<QString,double>(int, const QString &, const QString &, const QString &) const>(74, 2, QMC::AccessPrivate, 0x80000000 | 75, {{
            { QMetaType::Int, 76 }, { QMetaType::QString, 77 }, { QMetaType::QString, 78 }, { QMetaType::QString, 79 },
        }}),
        // Slot 'buildProtocolDistribution'
        QtMocHelpers::SlotData<QMap<QString,double>(int, const QString &, const QString &) const>(74, 2, QMC::AccessPrivate | QMC::MethodCloned, 0x80000000 | 75, {{
            { QMetaType::Int, 76 }, { QMetaType::QString, 77 }, { QMetaType::QString, 78 },
        }}),
        // Slot 'buildProtocolDistribution'
        QtMocHelpers::SlotData<QMap<QString,double>(int, const QString &) const>(74, 2, QMC::AccessPrivate | QMC::MethodCloned, 0x80000000 | 75, {{
            { QMetaType::Int, 76 }, { QMetaType::QString, 77 },
        }}),
        // Slot 'buildProtocolDistribution'
        QtMocHelpers::SlotData<QMap<QString,double>(int) const>(74, 2, QMC::AccessPrivate | QMC::MethodCloned, 0x80000000 | 75, {{
            { QMetaType::Int, 76 },
        }}),
        // Slot 'onGopSelected'
        QtMocHelpers::SlotData<void(const nccs::GopSummaryItem &)>(80, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { 0x80000000 | 81, 82 },
        }}),
        // Slot 'onGopViewModeChanged'
        QtMocHelpers::SlotData<void(bool)>(83, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { QMetaType::Bool, 84 },
        }}),
    };
    QtMocHelpers::UintData qt_properties {
    };
    QtMocHelpers::UintData qt_enums {
    };
    return QtMocHelpers::metaObjectData<RTSPAnalysisPage, qt_meta_tag_ZN4nccs16RTSPAnalysisPageE_t>(QMC::MetaObjectFlag{}, qt_stringData,
            qt_methods, qt_properties, qt_enums);
}
Q_CONSTINIT const QMetaObject nccs::RTSPAnalysisPage::staticMetaObject = { {
    QMetaObject::SuperData::link<QWidget::staticMetaObject>(),
    qt_staticMetaObjectStaticContent<qt_meta_tag_ZN4nccs16RTSPAnalysisPageE_t>.stringdata,
    qt_staticMetaObjectStaticContent<qt_meta_tag_ZN4nccs16RTSPAnalysisPageE_t>.data,
    qt_static_metacall,
    nullptr,
    qt_staticMetaObjectRelocatingContent<qt_meta_tag_ZN4nccs16RTSPAnalysisPageE_t>.metaTypes,
    nullptr
} };

void nccs::RTSPAnalysisPage::qt_static_metacall(QObject *_o, QMetaObject::Call _c, int _id, void **_a)
{
    auto *_t = static_cast<RTSPAnalysisPage *>(_o);
    if (_c == QMetaObject::InvokeMetaMethod) {
        switch (_id) {
        case 0: _t->onPlayClicked(); break;
        case 1: _t->onPauseClicked(); break;
        case 2: _t->onExportJson(); break;
        case 3: _t->onExportMarkdown(); break;
        case 4: _t->onRefreshEnvironment(); break;
        case 5: _t->onNaluAutoScrollToggled(); break;
        case 6: _t->onNaluTabChanged((*reinterpret_cast<std::add_pointer_t<int>>(_a[1]))); break;
        case 7: _t->onToggleProbeLinkage((*reinterpret_cast<std::add_pointer_t<bool>>(_a[1]))); break;
        case 8: _t->onProbeCommandRequested(); break;
        case 9: _t->updateRefreshCountdown(); break;
        case 10: _t->onAiSaveConfig(); break;
        case 11: _t->onAiDeleteConfig(); break;
        case 12: _t->onAiProviderSelectionChanged((*reinterpret_cast<std::add_pointer_t<int>>(_a[1]))); break;
        case 13: _t->onAiTestConnection(); break;
        case 14: _t->onAiTestToolCall(); break;
        case 15: _t->onAiRefreshModels(); break;
        case 16: _t->onAiRunAnalysis(); break;
        case 17: _t->onAiExportContext(); break;
        case 18: _t->onAiCopyContext(); break;
        case 19: _t->onAiExportChatHistory(); break;
        case 20: _t->onAiNewChat(); break;
        case 21: _t->onAiClearChatHistory(); break;
        case 22: _t->onAiToggleImmersiveChat(); break;
        case 23: _t->onRtspHistorySelected((*reinterpret_cast<std::add_pointer_t<int>>(_a[1]))); break;
        case 24: _t->onRtspHistoryClearRequested(); break;
        case 25: _t->onSignalingRecordCaptured((*reinterpret_cast<std::add_pointer_t<SignalingRecord>>(_a[1]))); break;
        case 26: _t->onSignalingRecordSelected((*reinterpret_cast<std::add_pointer_t<SignalingRecord>>(_a[1]))); break;
        case 27: _t->onAnomalyDetected((*reinterpret_cast<std::add_pointer_t<QString>>(_a[1])),(*reinterpret_cast<std::add_pointer_t<QString>>(_a[2]))); break;
        case 28: _t->onSdpParsed((*reinterpret_cast<std::add_pointer_t<SDPInfo>>(_a[1]))); break;
        case 29: _t->onRtpStatsUpdated((*reinterpret_cast<std::add_pointer_t<RTPStats>>(_a[1]))); break;
        case 30: _t->onNaluCaptured((*reinterpret_cast<std::add_pointer_t<NALUInfo>>(_a[1]))); break;
        case 31: _t->onGopMetricsUpdated((*reinterpret_cast<std::add_pointer_t<nccs::GOPMetrics>>(_a[1]))); break;
        case 32: _t->onMetadataReady((*reinterpret_cast<std::add_pointer_t<int>>(_a[1])),(*reinterpret_cast<std::add_pointer_t<nccs::StreamMetadata>>(_a[2]))); break;
        case 33: _t->onConnectionStatusChanged((*reinterpret_cast<std::add_pointer_t<QString>>(_a[1]))); break;
        case 34: _t->onErrorOccurred((*reinterpret_cast<std::add_pointer_t<QString>>(_a[1]))); break;
        case 35: _t->onAudioVideoSyncUpdated((*reinterpret_cast<std::add_pointer_t<nccs::AudioVideoSyncMetrics>>(_a[1]))); break;
        case 36: _t->onNaluBatchTimeout(); break;
        case 37: _t->checkNaluAutoScrollState(); break;
        case 38: _t->updateGopBar(); break;
        case 39: _t->onProbeSummaryReceived((*reinterpret_cast<std::add_pointer_t<nccs::ProbeSummary>>(_a[1]))); break;
        case 40: _t->onProbeConnectionChanged((*reinterpret_cast<std::add_pointer_t<bool>>(_a[1]))); break;
        case 41: _t->onProbeLogMessage((*reinterpret_cast<std::add_pointer_t<QString>>(_a[1])),(*reinterpret_cast<std::add_pointer_t<QString>>(_a[2]))); break;
        case 42: _t->onExpertRowChanged((*reinterpret_cast<std::add_pointer_t<QModelIndex>>(_a[1])),(*reinterpret_cast<std::add_pointer_t<QModelIndex>>(_a[2]))); break;
        case 43: _t->onLogFileTailTimeout(); break;
        case 44: _t->updateProtocolPie(); break;
        case 45: { QMap<QString,double> _r = _t->buildProtocolDistribution((*reinterpret_cast<std::add_pointer_t<int>>(_a[1])),(*reinterpret_cast<std::add_pointer_t<QString>>(_a[2])),(*reinterpret_cast<std::add_pointer_t<QString>>(_a[3])),(*reinterpret_cast<std::add_pointer_t<QString>>(_a[4])));
            if (_a[0]) *reinterpret_cast<QMap<QString,double>*>(_a[0]) = std::move(_r); }  break;
        case 46: { QMap<QString,double> _r = _t->buildProtocolDistribution((*reinterpret_cast<std::add_pointer_t<int>>(_a[1])),(*reinterpret_cast<std::add_pointer_t<QString>>(_a[2])),(*reinterpret_cast<std::add_pointer_t<QString>>(_a[3])));
            if (_a[0]) *reinterpret_cast<QMap<QString,double>*>(_a[0]) = std::move(_r); }  break;
        case 47: { QMap<QString,double> _r = _t->buildProtocolDistribution((*reinterpret_cast<std::add_pointer_t<int>>(_a[1])),(*reinterpret_cast<std::add_pointer_t<QString>>(_a[2])));
            if (_a[0]) *reinterpret_cast<QMap<QString,double>*>(_a[0]) = std::move(_r); }  break;
        case 48: { QMap<QString,double> _r = _t->buildProtocolDistribution((*reinterpret_cast<std::add_pointer_t<int>>(_a[1])));
            if (_a[0]) *reinterpret_cast<QMap<QString,double>*>(_a[0]) = std::move(_r); }  break;
        case 49: _t->onGopSelected((*reinterpret_cast<std::add_pointer_t<nccs::GopSummaryItem>>(_a[1]))); break;
        case 50: _t->onGopViewModeChanged((*reinterpret_cast<std::add_pointer_t<bool>>(_a[1]))); break;
        default: ;
        }
    }
    if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        switch (_id) {
        default: *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType(); break;
        case 31:
            switch (*reinterpret_cast<int*>(_a[1])) {
            default: *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType(); break;
            case 0:
                *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType::fromType< nccs::GOPMetrics >(); break;
            }
            break;
        case 32:
            switch (*reinterpret_cast<int*>(_a[1])) {
            default: *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType(); break;
            case 1:
                *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType::fromType< nccs::StreamMetadata >(); break;
            }
            break;
        case 35:
            switch (*reinterpret_cast<int*>(_a[1])) {
            default: *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType(); break;
            case 0:
                *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType::fromType< nccs::AudioVideoSyncMetrics >(); break;
            }
            break;
        case 39:
            switch (*reinterpret_cast<int*>(_a[1])) {
            default: *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType(); break;
            case 0:
                *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType::fromType< nccs::ProbeSummary >(); break;
            }
            break;
        }
    }
}

const QMetaObject *nccs::RTSPAnalysisPage::metaObject() const
{
    return QObject::d_ptr->metaObject ? QObject::d_ptr->dynamicMetaObject() : &staticMetaObject;
}

void *nccs::RTSPAnalysisPage::qt_metacast(const char *_clname)
{
    if (!_clname) return nullptr;
    if (!strcmp(_clname, qt_staticMetaObjectStaticContent<qt_meta_tag_ZN4nccs16RTSPAnalysisPageE_t>.strings))
        return static_cast<void*>(this);
    return QWidget::qt_metacast(_clname);
}

int nccs::RTSPAnalysisPage::qt_metacall(QMetaObject::Call _c, int _id, void **_a)
{
    _id = QWidget::qt_metacall(_c, _id, _a);
    if (_id < 0)
        return _id;
    if (_c == QMetaObject::InvokeMetaMethod) {
        if (_id < 51)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 51;
    }
    if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        if (_id < 51)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 51;
    }
    return _id;
}
QT_WARNING_POP
