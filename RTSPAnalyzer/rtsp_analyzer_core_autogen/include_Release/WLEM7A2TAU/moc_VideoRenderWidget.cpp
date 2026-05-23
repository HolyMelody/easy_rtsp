/****************************************************************************
** Meta object code from reading C++ file 'VideoRenderWidget.h'
**
** Created by: The Qt Meta Object Compiler version 69 (Qt 6.11.0)
**
** WARNING! All changes made in this file will be lost!
*****************************************************************************/

#include "../../../src/ui/qt/VideoRenderWidget.h"
#include <QtGui/qtextcursor.h>
#include <QtCore/qmetatype.h>

#include <QtCore/qtmochelpers.h>

#include <memory>


#include <QtCore/qxptype_traits.h>
#if !defined(Q_MOC_OUTPUT_REVISION)
#error "The header file 'VideoRenderWidget.h' doesn't include <QObject>."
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
struct qt_meta_tag_ZN4nccs17VideoRenderWidgetE_t {};
} // unnamed namespace

template <> constexpr inline auto nccs::VideoRenderWidget::qt_create_metaobjectdata<qt_meta_tag_ZN4nccs17VideoRenderWidgetE_t>()
{
    namespace QMC = QtMocConstants;
    QtMocHelpers::StringRefStorage qt_stringData {
        "nccs::VideoRenderWidget",
        "frameReceived",
        "",
        "frameData",
        "width",
        "height",
        "pts",
        "isAudio",
        "isKeyFrame",
        "pictType",
        "bitstreamSize",
        "metadataReceived",
        "channelId",
        "nccs::StreamMetadata",
        "metadata",
        "sdpInfoReceived",
        "nccs::SDPInfo",
        "sdpInfo",
        "playbackStatusText",
        "text",
        "playbackErrorText",
        "updateFrame",
        "onStatusChanged",
        "std::string",
        "status",
        "onErrorOccurred",
        "error",
        "handleFrameReceived",
        "handleMetadataReceived"
    };

    QtMocHelpers::UintData qt_methods {
        // Signal 'frameReceived'
        QtMocHelpers::SignalData<void(const QByteArray &, int, int, qint64, bool, bool, int, int)>(1, 2, QMC::AccessPublic, QMetaType::Void, {{
            { QMetaType::QByteArray, 3 }, { QMetaType::Int, 4 }, { QMetaType::Int, 5 }, { QMetaType::LongLong, 6 },
            { QMetaType::Bool, 7 }, { QMetaType::Bool, 8 }, { QMetaType::Int, 9 }, { QMetaType::Int, 10 },
        }}),
        // Signal 'metadataReceived'
        QtMocHelpers::SignalData<void(int, const nccs::StreamMetadata &)>(11, 2, QMC::AccessPublic, QMetaType::Void, {{
            { QMetaType::Int, 12 }, { 0x80000000 | 13, 14 },
        }}),
        // Signal 'sdpInfoReceived'
        QtMocHelpers::SignalData<void(int, const nccs::SDPInfo &)>(15, 2, QMC::AccessPublic, QMetaType::Void, {{
            { QMetaType::Int, 12 }, { 0x80000000 | 16, 17 },
        }}),
        // Signal 'playbackStatusText'
        QtMocHelpers::SignalData<void(const QString &)>(18, 2, QMC::AccessPublic, QMetaType::Void, {{
            { QMetaType::QString, 19 },
        }}),
        // Signal 'playbackErrorText'
        QtMocHelpers::SignalData<void(const QString &)>(20, 2, QMC::AccessPublic, QMetaType::Void, {{
            { QMetaType::QString, 19 },
        }}),
        // Slot 'updateFrame'
        QtMocHelpers::SlotData<void()>(21, 2, QMC::AccessPrivate, QMetaType::Void),
        // Slot 'onStatusChanged'
        QtMocHelpers::SlotData<void(const std::string &)>(22, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { 0x80000000 | 23, 24 },
        }}),
        // Slot 'onErrorOccurred'
        QtMocHelpers::SlotData<void(const std::string &)>(25, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { 0x80000000 | 23, 26 },
        }}),
        // Slot 'handleFrameReceived'
        QtMocHelpers::SlotData<void(const QByteArray &, int, int, qint64, bool, bool, int, int)>(27, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { QMetaType::QByteArray, 3 }, { QMetaType::Int, 4 }, { QMetaType::Int, 5 }, { QMetaType::LongLong, 6 },
            { QMetaType::Bool, 7 }, { QMetaType::Bool, 8 }, { QMetaType::Int, 9 }, { QMetaType::Int, 10 },
        }}),
        // Slot 'handleMetadataReceived'
        QtMocHelpers::SlotData<void(int, const nccs::StreamMetadata &)>(28, 2, QMC::AccessPrivate, QMetaType::Void, {{
            { QMetaType::Int, 12 }, { 0x80000000 | 13, 14 },
        }}),
    };
    QtMocHelpers::UintData qt_properties {
    };
    QtMocHelpers::UintData qt_enums {
    };
    return QtMocHelpers::metaObjectData<VideoRenderWidget, qt_meta_tag_ZN4nccs17VideoRenderWidgetE_t>(QMC::MetaObjectFlag{}, qt_stringData,
            qt_methods, qt_properties, qt_enums);
}
Q_CONSTINIT const QMetaObject nccs::VideoRenderWidget::staticMetaObject = { {
    QMetaObject::SuperData::link<QWidget::staticMetaObject>(),
    qt_staticMetaObjectStaticContent<qt_meta_tag_ZN4nccs17VideoRenderWidgetE_t>.stringdata,
    qt_staticMetaObjectStaticContent<qt_meta_tag_ZN4nccs17VideoRenderWidgetE_t>.data,
    qt_static_metacall,
    nullptr,
    qt_staticMetaObjectRelocatingContent<qt_meta_tag_ZN4nccs17VideoRenderWidgetE_t>.metaTypes,
    nullptr
} };

void nccs::VideoRenderWidget::qt_static_metacall(QObject *_o, QMetaObject::Call _c, int _id, void **_a)
{
    auto *_t = static_cast<VideoRenderWidget *>(_o);
    if (_c == QMetaObject::InvokeMetaMethod) {
        switch (_id) {
        case 0: _t->frameReceived((*reinterpret_cast<std::add_pointer_t<QByteArray>>(_a[1])),(*reinterpret_cast<std::add_pointer_t<int>>(_a[2])),(*reinterpret_cast<std::add_pointer_t<int>>(_a[3])),(*reinterpret_cast<std::add_pointer_t<qint64>>(_a[4])),(*reinterpret_cast<std::add_pointer_t<bool>>(_a[5])),(*reinterpret_cast<std::add_pointer_t<bool>>(_a[6])),(*reinterpret_cast<std::add_pointer_t<int>>(_a[7])),(*reinterpret_cast<std::add_pointer_t<int>>(_a[8]))); break;
        case 1: _t->metadataReceived((*reinterpret_cast<std::add_pointer_t<int>>(_a[1])),(*reinterpret_cast<std::add_pointer_t<nccs::StreamMetadata>>(_a[2]))); break;
        case 2: _t->sdpInfoReceived((*reinterpret_cast<std::add_pointer_t<int>>(_a[1])),(*reinterpret_cast<std::add_pointer_t<nccs::SDPInfo>>(_a[2]))); break;
        case 3: _t->playbackStatusText((*reinterpret_cast<std::add_pointer_t<QString>>(_a[1]))); break;
        case 4: _t->playbackErrorText((*reinterpret_cast<std::add_pointer_t<QString>>(_a[1]))); break;
        case 5: _t->updateFrame(); break;
        case 6: _t->onStatusChanged((*reinterpret_cast<std::add_pointer_t<std::string>>(_a[1]))); break;
        case 7: _t->onErrorOccurred((*reinterpret_cast<std::add_pointer_t<std::string>>(_a[1]))); break;
        case 8: _t->handleFrameReceived((*reinterpret_cast<std::add_pointer_t<QByteArray>>(_a[1])),(*reinterpret_cast<std::add_pointer_t<int>>(_a[2])),(*reinterpret_cast<std::add_pointer_t<int>>(_a[3])),(*reinterpret_cast<std::add_pointer_t<qint64>>(_a[4])),(*reinterpret_cast<std::add_pointer_t<bool>>(_a[5])),(*reinterpret_cast<std::add_pointer_t<bool>>(_a[6])),(*reinterpret_cast<std::add_pointer_t<int>>(_a[7])),(*reinterpret_cast<std::add_pointer_t<int>>(_a[8]))); break;
        case 9: _t->handleMetadataReceived((*reinterpret_cast<std::add_pointer_t<int>>(_a[1])),(*reinterpret_cast<std::add_pointer_t<nccs::StreamMetadata>>(_a[2]))); break;
        default: ;
        }
    }
    if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        switch (_id) {
        default: *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType(); break;
        case 1:
            switch (*reinterpret_cast<int*>(_a[1])) {
            default: *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType(); break;
            case 1:
                *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType::fromType< nccs::StreamMetadata >(); break;
            }
            break;
        case 2:
            switch (*reinterpret_cast<int*>(_a[1])) {
            default: *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType(); break;
            case 1:
                *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType::fromType< nccs::SDPInfo >(); break;
            }
            break;
        case 9:
            switch (*reinterpret_cast<int*>(_a[1])) {
            default: *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType(); break;
            case 1:
                *reinterpret_cast<QMetaType *>(_a[0]) = QMetaType::fromType< nccs::StreamMetadata >(); break;
            }
            break;
        }
    }
    if (_c == QMetaObject::IndexOfMethod) {
        if (QtMocHelpers::indexOfMethod<void (VideoRenderWidget::*)(const QByteArray & , int , int , qint64 , bool , bool , int , int )>(_a, &VideoRenderWidget::frameReceived, 0))
            return;
        if (QtMocHelpers::indexOfMethod<void (VideoRenderWidget::*)(int , const nccs::StreamMetadata & )>(_a, &VideoRenderWidget::metadataReceived, 1))
            return;
        if (QtMocHelpers::indexOfMethod<void (VideoRenderWidget::*)(int , const nccs::SDPInfo & )>(_a, &VideoRenderWidget::sdpInfoReceived, 2))
            return;
        if (QtMocHelpers::indexOfMethod<void (VideoRenderWidget::*)(const QString & )>(_a, &VideoRenderWidget::playbackStatusText, 3))
            return;
        if (QtMocHelpers::indexOfMethod<void (VideoRenderWidget::*)(const QString & )>(_a, &VideoRenderWidget::playbackErrorText, 4))
            return;
    }
}

const QMetaObject *nccs::VideoRenderWidget::metaObject() const
{
    return QObject::d_ptr->metaObject ? QObject::d_ptr->dynamicMetaObject() : &staticMetaObject;
}

void *nccs::VideoRenderWidget::qt_metacast(const char *_clname)
{
    if (!_clname) return nullptr;
    if (!strcmp(_clname, qt_staticMetaObjectStaticContent<qt_meta_tag_ZN4nccs17VideoRenderWidgetE_t>.strings))
        return static_cast<void*>(this);
    return QWidget::qt_metacast(_clname);
}

int nccs::VideoRenderWidget::qt_metacall(QMetaObject::Call _c, int _id, void **_a)
{
    _id = QWidget::qt_metacall(_c, _id, _a);
    if (_id < 0)
        return _id;
    if (_c == QMetaObject::InvokeMetaMethod) {
        if (_id < 10)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 10;
    }
    if (_c == QMetaObject::RegisterMethodArgumentMetaType) {
        if (_id < 10)
            qt_static_metacall(this, _c, _id, _a);
        _id -= 10;
    }
    return _id;
}

// SIGNAL 0
void nccs::VideoRenderWidget::frameReceived(const QByteArray & _t1, int _t2, int _t3, qint64 _t4, bool _t5, bool _t6, int _t7, int _t8)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 0, nullptr, _t1, _t2, _t3, _t4, _t5, _t6, _t7, _t8);
}

// SIGNAL 1
void nccs::VideoRenderWidget::metadataReceived(int _t1, const nccs::StreamMetadata & _t2)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 1, nullptr, _t1, _t2);
}

// SIGNAL 2
void nccs::VideoRenderWidget::sdpInfoReceived(int _t1, const nccs::SDPInfo & _t2)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 2, nullptr, _t1, _t2);
}

// SIGNAL 3
void nccs::VideoRenderWidget::playbackStatusText(const QString & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 3, nullptr, _t1);
}

// SIGNAL 4
void nccs::VideoRenderWidget::playbackErrorText(const QString & _t1)
{
    QMetaObject::activate<void>(this, &staticMetaObject, 4, nullptr, _t1);
}
QT_WARNING_POP
