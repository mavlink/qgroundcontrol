#include "FlyViewVirtualJoystickGrabUITest.h"

#include <QtCore/QPointer>
#include <QtCore/QScopeGuard>
#include <QtGui/QPointingDevice>
#include <QtPositioning/QGeoCoordinate>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "AppSettings.h"
#include "Fact.h"
#include "FirmwarePluginManager.h"
#include "GeoMapCamera.h"
#include "MockLink.h"
#include "QGCMAVLink.h"
#include "SettingsManager.h"
#include "Vehicle.h"

UT_REGISTER_TEST(FlyViewVirtualJoystickGrabUITest, TestLabel::Integration)

namespace {

/// The virtual joysticks' thumb pads that are shown under @p item, in tree order.
void collectThumbPads(QQuickItem* item, QList<QQuickItem*>& pads)
{
    if (!item->isVisible()) {
        return;
    }
    if (item->property("touchActive").isValid()) {
        pads.append(item);
        return;
    }
    for (QQuickItem* const child : item->childItems()) {
        collectThumbPads(child, pads);
    }
}

}  // namespace

void FlyViewVirtualJoystickGrabUITest::_testMouseDragOnPadKeepsTheStickAndDoesNotPanTheMap()
{
    if (!FirmwarePluginManager::instance()->firmwareClassSupported(QGCMAVLink::FirmwareClassPX4)) {
        QSKIP("PX4 support not registered in this build");
    }

    AppSettings* const settings = SettingsManager::instance()->appSettings();
    Fact* const virtualJoystick = settings->virtualJoystick();
    Fact* const autoCenter = settings->virtualJoystickAutoCenterThrottle();
    const auto restoreSettings = qScopeGuard([virtualJoystick, autoCenter, joystickValue = virtualJoystick->rawValue(), centerValue = autoCenter->rawValue()] {
        virtualJoystick->setRawValue(joystickValue);
        autoCenter->setRawValue(centerValue);
    });
    virtualJoystick->setRawValue(true);
    autoCenter->setRawValue(true);

    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [this](QPointer<MockLink>, Vehicle*) {
                        QList<QQuickItem*> pads;
                        QVERIFY_TRUE_WAIT(([&] {
                                              pads.clear();
                                              collectThumbPads(_rootItem, pads);
                                              return pads.size() == 2;
                                          })(),
                                          TestTimeout::mediumMs());
                        // The adapter is reparented by its PipState, so find the map through its viewport (as FlyViewGeoUITest does)
                        QQuickItem* const viewport = findVisibleItem(_rootItem, QStringLiteral("geoMapViewport"), TestTimeout::mediumMs());
                        QVERIFY2(viewport, "GeoMap viewport not visible");
                        auto* const cam = viewport->parentItem()->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
                        QVERIFY2(cam, "GeoMapCamera not found");

                        QQuickItem* const pad = pads.at(0);
                        const QPoint padCenter = pad->mapToScene(QPointF(pad->width() / 2, pad->height() / 2)).toPoint();
                        const QGeoCoordinate centerBeforePan = cam->center();

                        // A press on the pad drives the stick
                        QTest::mousePress(_window, Qt::LeftButton, Qt::NoModifier, padCenter);
                        QTRY_VERIFY(pad->property("touchActive").toBool());

                        // Dragging well past the map's drag threshold must not let the pan DragHandler take the grab:
                        // the stick follows the drag and the map does not pan. Assert while the mouse is still
                        // down, before releasing: the pad re-centers on release, so the state during the drag
                        // is not observable afterwards (a full press-move-release helper such as dragMouse()
                        // ends with the release that resets the pad).
                        const QPoint dragEnd(padCenter.x() + 150, padCenter.y() - 60);
                        const QPoint delta = dragEnd - padCenter;
                        for (int i = 1; i <= 10; i++) {
                            QTest::mouseMove(_window, padCenter + ((delta * i) / 10));
                        }
                        QVERIFY(pad->property("touchActive").toBool());
                        QVERIFY(pad->property("stickPositionX").toDouble() > pad->width() / 2);
                        QVERIFY(cam->center().distanceTo(centerBeforePan) < 1.0);

                        // Releasing ends the drag and re-centers the stick, still without panning
                        QTest::mouseRelease(_window, Qt::LeftButton, Qt::NoModifier, dragEnd);
                        QTRY_VERIFY(!pad->property("touchActive").toBool());
                        QTRY_COMPARE(pad->property("stickPositionX").toDouble(), pad->width() / 2);
                        QTRY_COMPARE(pad->property("stickPositionY").toDouble(), pad->height() / 2);
                        QVERIFY(cam->center().distanceTo(centerBeforePan) < 1.0);
                    });
}

void FlyViewVirtualJoystickGrabUITest::_testTouchDragOnPadKeepsTheStickAndDoesNotPanTheMap()
{
    if (!FirmwarePluginManager::instance()->firmwareClassSupported(QGCMAVLink::FirmwareClassPX4)) {
        QSKIP("PX4 support not registered in this build");
    }

    AppSettings* const settings = SettingsManager::instance()->appSettings();
    Fact* const virtualJoystick = settings->virtualJoystick();
    Fact* const autoCenter = settings->virtualJoystickAutoCenterThrottle();
    const auto restoreSettings = qScopeGuard([virtualJoystick, autoCenter, joystickValue = virtualJoystick->rawValue(), centerValue = autoCenter->rawValue()] {
        virtualJoystick->setRawValue(joystickValue);
        autoCenter->setRawValue(centerValue);
    });
    virtualJoystick->setRawValue(true);
    autoCenter->setRawValue(true);

    runWithMockLink([] { return MockLink::startPX4MockLink(); },
                    [this](QPointer<MockLink>, Vehicle*) {
                        QList<QQuickItem*> pads;
                        QVERIFY_TRUE_WAIT(([&] {
                                              pads.clear();
                                              collectThumbPads(_rootItem, pads);
                                              return pads.size() == 2;
                                          })(),
                                          TestTimeout::mediumMs());
                        // The adapter is reparented by its PipState, so find the map through its viewport (as FlyViewGeoUITest does)
                        QQuickItem* const viewport = findVisibleItem(_rootItem, QStringLiteral("geoMapViewport"), TestTimeout::mediumMs());
                        QVERIFY2(viewport, "GeoMap viewport not visible");
                        auto* const cam = viewport->parentItem()->findChild<GeoMapCamera*>(QStringLiteral("geoMapCamera"));
                        QVERIFY2(cam, "GeoMapCamera not found");

                        QQuickItem* const pad = pads.at(0);
                        const QPoint padCenter = pad->mapToScene(QPointF(pad->width() / 2, pad->height() / 2)).toPoint();
                        const QGeoCoordinate centerBeforePan = cam->center();

                        // A touch on the pad drives the stick, and the map's pan DragHandler stays
                        // disabled while the thumb is down
                        QPointingDevice* const touchScreen = QTest::createTouchDevice();
                        QTest::QTouchEventSequence touch = QTest::touchEvent(_window, touchScreen, false);
                        touch.press(0, padCenter).commit();
                        QTRY_VERIFY(pad->property("touchActive").toBool());

                        // Dragging well past the map's drag threshold must not pan the map
                        const QPoint dragEnd(padCenter.x() + 150, padCenter.y() - 60);
                        const QPoint delta = dragEnd - padCenter;
                        for (int i = 1; i <= 10; i++) {
                            touch.move(0, padCenter + ((delta * i) / 10)).commit();
                        }
                        QVERIFY(pad->property("touchActive").toBool());
                        QVERIFY(pad->property("stickPositionX").toDouble() > pad->width() / 2);
                        QVERIFY(cam->center().distanceTo(centerBeforePan) < 1.0);

                        touch.release(0, dragEnd).commit();
                        QTRY_VERIFY(!pad->property("touchActive").toBool());
                        QVERIFY(cam->center().distanceTo(centerBeforePan) < 1.0);
                    });
}
