/****************************************************************************
** Meta object code from reading C++ file 'TSharkProcess.h'
**
** Created by: The Qt Meta Object Compiler version 69 (Qt 6.11.0)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include "../../../src/infrastructure/network/TSharkProcess.h"
#include <QtCore/qmetatype.h>
#include <QtCore/QList>

#include <QtCore/qtmochelpers.h>

#include <memory>


#include <QtCore/qxptype_traits.h>
#if !defined(Q_MOC_OUTPUT_REVISION)
#error "The header file 'TSharkProcess.h' doesn't include <QObject>."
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
struct qt_meta_tag_ZN4nccs13TSharkProcessE_t {};
} // unnamed namespace

template <> constexpr inline auto nccs::TSharkProcess::qt_create_metaobjectdata<qt_meta_tag_ZN4nccs13TSharkProcessE_t>()
{
    namespace QMC = QtMocConstants;
    QtMocHelpers::StringRefStorage qt_stringData {
        "nccs::TSharkProcess",
        "dataReceivedForWorker",
        "",
        "data",
        "resetWorker",
        "packetReceived",
        "TSharkPacket",
        "packet",
        "packetsReceivedBatch",
        "QList<TSharkPacket>",
        "packets",
        "analysisFinished",
        "errorOccurred",
        "error",
        "progressUpdated",
        "percentage",
        "onProcessFinished",
        "exitCode",
        "QProcess::ExitStatus",
        "exitStatus",
        "onReadyReadStandardOutput",
        "onReadyReadStandardError"
    };

    QtMocHelpers::UintData qt_methods {
        // Signal 'dataReceivedForWorker'
        QtMocHelpers::SignalData<void(const QByteArray &)>(1, 2, QMC::AccessPublic, QMetaType::Void, {{
            { QMetaType::QByteArray, 3 },
        }}),
        // Signal 'resetWorker'
        QtMocHelpers::SignalData<void()>(4, 2, QMC::AccessPublic, QMetaType::Void),
        // Signal 'packetReceived'
        QtMocHelpers::SignalData<void(const TSharkPacket &)>(5, 2, QMC::AccessPublic, QMetaType::Void, {{
            { 0x80000000 | 6, 7 },
        }}),
        // Signal 'packetsReceivedBatch'
        QtMocHelpers::SignalData<void(const QVector<TSharkPacket> &)>(8, 2, QMC::AccessPublic, QMetaType::Void, {{
            { 0x80000000 | 9, 10 },
        }}),
        // Signal 'analysisFinished'
        QtMocHelpers::SignalData<void(const QVector<TSharkPacket> &)>(11, 2, QMC::AccessPublic, QMetaType::Void, {{
            { 0x80000000 | 9, 10 },
        }}),
        // Signal 'errorOccurred'
        QtMocHelpers::SignalData<void(const QString &)>(12, 2, QMC::AccessPublic, QMetaType::Void, {{
            { QMetaType::QString, 13 },
        }}),
        // Signal 'progressUpdated'
        QtMocHelpers::SignalData<void(int)>(14, 2, QMC::AccessPublic, QMetaType::Void, {{
            { QMetaType::Int, 15 },
        }}),
        // Slot 'onProcessFinished'
        QtMocHelpers::SlotData<void(int, QProcess::ExitStatus)>(16, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { QMetaType::Int, 17 }, { 0x80000000 | 18, 19 },
        }}),
        // Slot 'onReadyReadStandardOutput'
        QtMocHelpers::SlotData<void()>(20, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onReadyReadStandardError'
        QtMocHelpers::SlotData<void()>(21, 2, QMC::AccessPrivate, QMetaType::Void),
    };
    QtMocHelpers::UintData qt_properties {
    };
    QtMocHelpers::UintData qt_enums {
    };
    return QtMocHelpers::metaObjectData<TSharkProcess, qt_meta_tag_ZN4nccs13TSharkProcessE_t>(QMC::MetaObjectFlag{}, qt_stringData,
            qt_methods, qt_properties, qt_enums);
}
Q_CONSTINIT const QMetaObject nccs::TSharkProcess::staticMetaObject = { {
    QMetaObject::SuperData::link<QObject::staticMetaObject>(),
    qt_staticMetaObjectStaticContent<qt_meta_tag_ZN4nccs13TSharkProcessE_t>.stringdata,
    qt_staticMetaObjectStaticContent<qt_meta_tag_ZN4nccs13TSharkProcessE_t>.data,
    qt_static_metacall,
    nullptr,
    qt_staticMetaObjectRelocatingContent<qt_meta_tag_ZN4nccs13TSharkProcessE_t>.metaTypes,
    nullptr
} };

void nccs::TSharkProcess::qt_static_metacall(QObject *_o, QMetaObject::Call _c, int _id, void **_a)
{
    auto *_t = static_cast<TSharkProcess *>(_o);
    if (_c == QMetaObject::InvokeMetaMethod) {
        switch (_id) {
        case 0: _t->dataReceivedForWorker((*reinterpret_cast<std::add_pointer_t<QByteArray>>(_a[1]))); break;
        case 1: _t->resetWorker(); break;
        case 2: _t->packetReceived((*reinterpret_cast<std::add_pointer_t<TSharkPacket>>(_a[1]))); break;
        case 3: _t->packetsReceivedBatch((*reinterpret_cast<std::add_pointer_t<QList<TSharkPacket>>>(_a[1]))); break;
        case 4: _t->analysisFinished((*reinterpret_cast<std::add_pointer_t<QList<TSharkPacket>>>(_a[1]))); break;
        case 5: _t->errorOccurred((*reinterpret_cast<std::add_pointer_t<QString>>(_a[1]))); break;
        case 6: _t->progressUpdated((*reinterpret_cast<std::add_pointer_t<int>>(_a[1]))); break;
        case 7: _t->onProcessFinished((*reinterpret_cast<std::add_pointer_t<int>>(_a[1])),(*reinterpret_cast<std::add_pointer_t<QProcess::ExitStatus>>(_a[2]))); break;
        case 8: _t->onReadyReadStandardOutput(); break;
        case 9: _t->onReadyReadStandardError(); break;
        default: ;
        }
    }
    if (_c == QMetaObject::IndexOfMethod) {
        if (QtMocHelpers::indexOfMethod<void (TSharkProcess::*)(const QByteArray & )>(_a, &TSharkProcess::dataReceivedForWorker, 0))
            return;
        if (QtMocHelpers::indexOfMethod<void (TSharkProcess::*)()>(_a, &TSharkProcess::resetWorker, 1))
            return;
        if (QtMocHelpers::indexOfMethod<void (TSharkProcess::*)(const TSharkPacket & )>(_a, &TSharkProcess::packetReceived, 2))
            return;
        if (QtMocHelpers::indexOfMethod<void (TSharkProcess::*)(const QVector<TSharkPacket> & )>(_a, &TSharkProcess::packetsReceivedBatch, 3))
            return;
        if (QtMocHelpers::indexOfMethod<void (TSharkProcess::*)(const QVector<TSharkPacket> & )>(_a, &TSharkProcess::analysisFinished, 4))
            return;
        if (QtMocHelpers::indexOfMethod<void (TSharkProcess::*)(const QString & )>(_a, &TSharkProcess::errorOccurred, 5))
            return;
        if (QtMocHelpers::indexOfMethod<void (TSharkProcess::*)(int )>(_a, &TSharkProcess::progressUpdated, 6))
            return;
    }
}

const QMetaObject *nccs::TSharkProcess::metaObject() const
{
    return QObject::d_ptr->metaObject ? QObject::d_ptr->dynamicMetaObject() : &staticMetaObject;
}

void *nccs::TSharkProcess::qt_metacast(const char *_clname)
{
    if (!_clname) return nullptr;
    if (!strcmp(_clname, qt_staticMetaObjectStaticContent<qt_meta_tag_ZN4nccs13TSharkProcessE_t>.strings))
        return static_cast<void*>(this);
    return QObject::qt_metacast(_clname);
}

int nccs::TSharkProcess::qt_metacall(QMetaObject::Call _c, int _id, void **_a)
{
    _id = QObject::qt_metacall(_c, _id, _a);
    if (_id < 0)
        return _id;
    if (_c == QMetaObject::InvokeMetaMethod) {
        if (_id < 10)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 10;
    }
    if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        if (_id < 10)
            *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType();
        _id -= 10;
    }
    return _id;
}

// SIGNAL 0
void nccs::TSharkProcess::dataReceivedForWorker(const QByteArray & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 0, nullptr, _t1);
}

// SIGNAL 1
void nccs::TSharkProcess::resetWorker()
{
    QMetaObject::activate(this, &staticMetaObject, 1, nullptr);
}

// SIGNAL 2
void nccs::TSharkProcess::packetReceived(const TSharkPacket & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 2, nullptr, _t1);
}

// SIGNAL 3
void nccs::TSharkProcess::packetsReceivedBatch(const QVector<TSharkPacket> & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 3, nullptr, _t1);
}

// SIGNAL 4
void nccs::TSharkProcess::analysisFinished(const QVector<TSharkPacket> & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 4, nullptr, _t1);
}

// SIGNAL 5
void nccs::TSharkProcess::errorOccurred(const QString & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 5, nullptr, _t1);
}

// SIGNAL 6
void nccs::TSharkProcess::progressUpdated(int _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 6, nullptr, _t1);
}
QT_WARNING_POP
