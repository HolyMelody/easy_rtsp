/****************************************************************************
** Meta object code from reading C++ file 'RTSPAnalyzerThread.h'
**
** Created by: The Qt Meta Object Compiler version 69 (Qt 6.11.0)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include "../../../src/analysis/RTSPAnalyzerThread.h"
#include <QtCore/qmetatype.h>

#include <QtCore/qtmochelpers.h>

#include <memory>


#include <QtCore/qxptype_traits.h>
#if !defined(Q_MOC_OUTPUT_REVISION)
#error "The header file 'RTSPAnalyzerThread.h' doesn't include <QObject>."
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
struct qt_meta_tag_ZN4nccs18RTSPAnalyzerThreadE_t {};
} // unnamed namespace

template <> constexpr inline auto nccs::RTSPAnalyzerThread::qt_create_metaobjectdata<qt_meta_tag_ZN4nccs18RTSPAnalyzerThreadE_t>()
{
    namespace QMC = QtMocConstants;
    QtMocHelpers::StringRefStorage qt_stringData {
        "nccs::RTSPAnalyzerThread",
        "analysisStarted",
        "",
        "analysisStopped",
        "errorOccurred",
        "error",
        "signalingRecordCaptured",
        "SignalingRecord",
        "record",
        "sdpParsed",
        "SDPInfo",
        "sdpInfo",
        "rtpStatsUpdated",
        "RTPStats",
        "stats",
        "anomalyDetected",
        "Anomaly",
        "anomaly",
        "naluCaptured",
        "NALUInfo",
        "info",
        "metadataReady",
        "channelId",
        "nccs::StreamMetadata",
        "metadata",
        "gopMetricsUpdated",
        "nccs::GOPMetrics",
        "metrics",
        "audioVideoSyncUpdated",
        "nccs::AudioVideoSyncMetrics",
        "connectionStatusChanged",
        "status",
        "rtpPortDiscovered",
        "port",
        "shadowPacketReceived",
        "nccs::PacketSummary",
        "packet"
    };

    QtMocHelpers::UintData qt_methods {
        // Signal 'analysisStarted'
        QtMocHelpers::SignalData<void()>(1, 2, QMC::AccessPublic, QMetaType::Void),
        // Signal 'analysisStopped'
        QtMocHelpers::SignalData<void()>(3, 2, QMC::AccessPublic, QMetaType::Void),
        // Signal 'errorOccurred'
        QtMocHelpers::SignalData<void(const QString &)>(4, 2, QMC::AccessPublic, QMetaType::Void, {{
            { QMetaType::QString, 5 },
        }}),
        // Signal 'signalingRecordCaptured'
        QtMocHelpers::SignalData<void(const SignalingRecord &)>(6, 2, QMC::AccessPublic, QMetaType::Void, {{
            { 0x80000000 | 7, 8 },
        }}),
        // Signal 'sdpParsed'
        QtMocHelpers::SignalData<void(const SDPInfo &)>(9, 2, QMC::AccessPublic, QMetaType::Void, {{
            { 0x80000000 | 10, 11 },
        }}),
        // Signal 'rtpStatsUpdated'
        QtMocHelpers::SignalData<void(const RTPStats &)>(12, 2, QMC::AccessPublic, QMetaType::Void, {{
            { 0x80000000 | 13, 14 },
        }}),
        // Signal 'anomalyDetected'
        QtMocHelpers::SignalData<void(const Anomaly &)>(15, 2, QMC::AccessPublic, QMetaType::Void, {{
            { 0x80000000 | 16, 17 },
        }}),
        // Signal 'naluCaptured'
        QtMocHelpers::SignalData<void(const NALUInfo &)>(18, 2, QMC::AccessPublic, QMetaType::Void, {{
            { 0x80000000 | 19, 20 },
        }}),
        // Signal 'metadataReady'
        QtMocHelpers::SignalData<void(int, const nccs::StreamMetadata &)>(21, 2, QMC::AccessPublic, QMetaType::Void, {{
            { QMetaType::Int, 22 }, { 0x80000000 | 23, 24 },
        }}),
        // Signal 'gopMetricsUpdated'
        QtMocHelpers::SignalData<void(const nccs::GOPMetrics &)>(25, 2, QMC::AccessPublic, QMetaType::Void, {{
            { 0x80000000 | 26, 27 },
        }}),
        // Signal 'audioVideoSyncUpdated'
        QtMocHelpers::SignalData<void(const nccs::AudioVideoSyncMetrics &)>(28, 2, QMC::AccessPublic, QMetaType::Void, {{
            { 0x80000000 | 29, 27 },
        }}),
        // Signal 'connectionStatusChanged'
        QtMocHelpers::SignalData<void(const QString &)>(30, 2, QMC::AccessPublic, QMetaType::Void, {{
            { QMetaType::QString, 31 },
        }}),
        // Signal 'rtpPortDiscovered'
        QtMocHelpers::SignalData<void(int)>(32, 2, QMC::AccessPublic, QMetaType::Void, {{
            { QMetaType::Int, 33 },
        }}),
        // Signal 'shadowPacketReceived'
        QtMocHelpers::SignalData<void(const nccs::PacketSummary &)>(34, 2, QMC::AccessPublic, QMetaType::Void, {{
            { 0x80000000 | 35, 36 },
        }}),
    };
    QtMocHelpers::UintData qt_properties {
    };
    QtMocHelpers::UintData qt_enums {
    };
    return QtMocHelpers::metaObjectData<RTSPAnalyzerThread, qt_meta_tag_ZN4nccs18RTSPAnalyzerThreadE_t>(QMC::MetaObjectFlag{}, qt_stringData,
            qt_methods, qt_properties, qt_enums);
}
Q_CONSTINIT const QMetaObject nccs::RTSPAnalyzerThread::staticMetaObject = { {
    QMetaObject::SuperData::link<QThread::staticMetaObject>(),
    qt_staticMetaObjectStaticContent<qt_meta_tag_ZN4nccs18RTSPAnalyzerThreadE_t>.stringdata,
    qt_staticMetaObjectStaticContent<qt_meta_tag_ZN4nccs18RTSPAnalyzerThreadE_t>.data,
    qt_static_metacall,
    nullptr,
    qt_staticMetaObjectRelocatingContent<qt_meta_tag_ZN4nccs18RTSPAnalyzerThreadE_t>.metaTypes,
    nullptr
} };

void nccs::RTSPAnalyzerThread::qt_static_metacall(QObject *_o, QMetaObject::Call _c, int _id, void **_a)
{
    auto *_t = static_cast<RTSPAnalyzerThread *>(_o);
    if (_c == QMetaObject::InvokeMetaMethod) {
        switch (_id) {
        case 0: _t->analysisStarted(); break;
        case 1: _t->analysisStopped(); break;
        case 2: _t->errorOccurred((*reinterpret_cast<std::add_pointer_t<QString>>(_a[1]))); break;
        case 3: _t->signalingRecordCaptured((*reinterpret_cast<std::add_pointer_t<SignalingRecord>>(_a[1]))); break;
        case 4: _t->sdpParsed((*reinterpret_cast<std::add_pointer_t<SDPInfo>>(_a[1]))); break;
        case 5: _t->rtpStatsUpdated((*reinterpret_cast<std::add_pointer_t<RTPStats>>(_a[1]))); break;
        case 6: _t->anomalyDetected((*reinterpret_cast<std::add_pointer_t<Anomaly>>(_a[1]))); break;
        case 7: _t->naluCaptured((*reinterpret_cast<std::add_pointer_t<NALUInfo>>(_a[1]))); break;
        case 8: _t->metadataReady((*reinterpret_cast<std::add_pointer_t<int>>(_a[1])),(*reinterpret_cast<std::add_pointer_t<nccs::StreamMetadata>>(_a[2]))); break;
        case 9: _t->gopMetricsUpdated((*reinterpret_cast<std::add_pointer_t<nccs::GOPMetrics>>(_a[1]))); break;
        case 10: _t->audioVideoSyncUpdated((*reinterpret_cast<std::add_pointer_t<nccs::AudioVideoSyncMetrics>>(_a[1]))); break;
        case 11: _t->connectionStatusChanged((*reinterpret_cast<std::add_pointer_t<QString>>(_a[1]))); break;
        case 12: _t->rtpPortDiscovered((*reinterpret_cast<std::add_pointer_t<int>>(_a[1]))); break;
        case 13: _t->shadowPacketReceived((*reinterpret_cast<std::add_pointer_t<nccs::PacketSummary>>(_a[1]))); break;
        default: ;
        }
    }
    if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        switch (_id) {
        default: *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType(); break;
        case 8:
            switch (*reinterpret_cast<int*>(_a[1])) {
            default: *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType(); break;
            case 1:
                *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType::fromType< nccs::StreamMetadata >(); break;
            }
            break;
        case 9:
            switch (*reinterpret_cast<int*>(_a[1])) {
            default: *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType(); break;
            case 0:
                *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType::fromType< nccs::GOPMetrics >(); break;
            }
            break;
        case 10:
            switch (*reinterpret_cast<int*>(_a[1])) {
            default: *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType(); break;
            case 0:
                *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType::fromType< nccs::AudioVideoSyncMetrics >(); break;
            }
            break;
        case 13:
            switch (*reinterpret_cast<int*>(_a[1])) {
            default: *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType(); break;
            case 0:
                *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType::fromType< nccs::PacketSummary >(); break;
            }
            break;
        }
    }
    if (_c == QMetaObject::IndexOfMethod) {
        if (QtMocHelpers::indexOfMethod<void (RTSPAnalyzerThread::*)()>(_a, &RTSPAnalyzerThread::analysisStarted, 0))
            return;
        if (QtMocHelpers::indexOfMethod<void (RTSPAnalyzerThread::*)()>(_a, &RTSPAnalyzerThread::analysisStopped, 1))
            return;
        if (QtMocHelpers::indexOfMethod<void (RTSPAnalyzerThread::*)(const QString & )>(_a, &RTSPAnalyzerThread::errorOccurred, 2))
            return;
        if (QtMocHelpers::indexOfMethod<void (RTSPAnalyzerThread::*)(const SignalingRecord & )>(_a, &RTSPAnalyzerThread::signalingRecordCaptured, 3))
            return;
        if (QtMocHelpers::indexOfMethod<void (RTSPAnalyzerThread::*)(const SDPInfo & )>(_a, &RTSPAnalyzerThread::sdpParsed, 4))
            return;
        if (QtMocHelpers::indexOfMethod<void (RTSPAnalyzerThread::*)(const RTPStats & )>(_a, &RTSPAnalyzerThread::rtpStatsUpdated, 5))
            return;
        if (QtMocHelpers::indexOfMethod<void (RTSPAnalyzerThread::*)(const Anomaly & )>(_a, &RTSPAnalyzerThread::anomalyDetected, 6))
            return;
        if (QtMocHelpers::indexOfMethod<void (RTSPAnalyzerThread::*)(const NALUInfo & )>(_a, &RTSPAnalyzerThread::naluCaptured, 7))
            return;
        if (QtMocHelpers::indexOfMethod<void (RTSPAnalyzerThread::*)(int , const nccs::StreamMetadata & )>(_a, &RTSPAnalyzerThread::metadataReady, 8))
            return;
        if (QtMocHelpers::indexOfMethod<void (RTSPAnalyzerThread::*)(const nccs::GOPMetrics & )>(_a, &RTSPAnalyzerThread::gopMetricsUpdated, 9))
            return;
        if (QtMocHelpers::indexOfMethod<void (RTSPAnalyzerThread::*)(const nccs::AudioVideoSyncMetrics & )>(_a, &RTSPAnalyzerThread::audioVideoSyncUpdated, 10))
            return;
        if (QtMocHelpers::indexOfMethod<void (RTSPAnalyzerThread::*)(const QString & )>(_a, &RTSPAnalyzerThread::connectionStatusChanged, 11))
            return;
        if (QtMocHelpers::indexOfMethod<void (RTSPAnalyzerThread::*)(int )>(_a, &RTSPAnalyzerThread::rtpPortDiscovered, 12))
            return;
        if (QtMocHelpers::indexOfMethod<void (RTSPAnalyzerThread::*)(const nccs::PacketSummary & )>(_a, &RTSPAnalyzerThread::shadowPacketReceived, 13))
            return;
    }
}

const QMetaObject *nccs::RTSPAnalyzerThread::metaObject() const
{
    return QObject::d_ptr->metaObject ? QObject::d_ptr->dynamicMetaObject() : &staticMetaObject;
}

void *nccs::RTSPAnalyzerThread::qt_metacast(const char *_clname)
{
    if (!_clname) return nullptr;
    if (!strcmp(_clname, qt_staticMetaObjectStaticContent<qt_meta_tag_ZN4nccs18RTSPAnalyzerThreadE_t>.strings))
        return static_cast<void*>(this);
    return QThread::qt_metacast(_clname);
}

int nccs::RTSPAnalyzerThread::qt_metacall(QMetaObject::Call _c, int _id, void **_a)
{
    _id = QThread::qt_metacall(_c, _id, _a);
    if (_id < 0)
        return _id;
    if (_c == QMetaObject::InvokeMetaMethod) {
        if (_id < 14)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 14;
    }
    if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        if (_id < 14)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 14;
    }
    return _id;
}

// SIGNAL 0
void nccs::RTSPAnalyzerThread::analysisStarted()
{
    QMetaObject::activate(this, &staticMetaObject, 0, nullptr);
}

// SIGNAL 1
void nccs::RTSPAnalyzerThread::analysisStopped()
{
    QMetaObject::activate(this, &staticMetaObject, 1, nullptr);
}

// SIGNAL 2
void nccs::RTSPAnalyzerThread::errorOccurred(const QString & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 2, nullptr, _t1);
}

// SIGNAL 3
void nccs::RTSPAnalyzerThread::signalingRecordCaptured(const SignalingRecord & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 3, nullptr, _t1);
}

// SIGNAL 4
void nccs::RTSPAnalyzerThread::sdpParsed(const SDPInfo & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 4, nullptr, _t1);
}

// SIGNAL 5
void nccs::RTSPAnalyzerThread::rtpStatsUpdated(const RTPStats & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 5, nullptr, _t1);
}

// SIGNAL 6
void nccs::RTSPAnalyzerThread::anomalyDetected(const Anomaly & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 6, nullptr, _t1);
}

// SIGNAL 7
void nccs::RTSPAnalyzerThread::naluCaptured(const NALUInfo & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 7, nullptr, _t1);
}

// SIGNAL 8
void nccs::RTSPAnalyzerThread::metadataReady(int _t1, const nccs::StreamMetadata & _t2)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 8, nullptr, _t1, _t2);
}

// SIGNAL 9
void nccs::RTSPAnalyzerThread::gopMetricsUpdated(const nccs::GOPMetrics & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 9, nullptr, _t1);
}

// SIGNAL 10
void nccs::RTSPAnalyzerThread::audioVideoSyncUpdated(const nccs::AudioVideoSyncMetrics & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 10, nullptr, _t1);
}

// SIGNAL 11
void nccs::RTSPAnalyzerThread::connectionStatusChanged(const QString & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 11, nullptr, _t1);
}

// SIGNAL 12
void nccs::RTSPAnalyzerThread::rtpPortDiscovered(int _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 12, nullptr, _t1);
}

// SIGNAL 13
void nccs::RTSPAnalyzerThread::shadowPacketReceived(const nccs::PacketSummary & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 13, nullptr, _t1);
}
QT_WARNING_POP
