#include "PX4SensorsItems.h"

#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

#include "UnitTestBase.h"

SensorsComponentController* PX4SensorsItems::panelController() const
{
    const QQuickItem* const panel = visibleItem(QStringLiteral("sensors_calibrationPanel"));
    return panel ? panel->property("sensorsController").value<SensorsComponentController*>() : nullptr;
}

void PX4SensorsItems::click(const QString& buttonName) const
{
    QVERIFY2(clickButtonScrolled(buttonName, QStringLiteral("setupPage_flickable")), qPrintable(QStringLiteral("Failed to click %1").arg(buttonName)));
}

void PX4SensorsItems::startCalibration(const QString& calibrateButtonName) const
{
    QVERIFY_NO_FAILURE(click(calibrateButtonName));

    // The panel shows what to do first: Start sends MAV_CMD_PREFLIGHT_CALIBRATION
    const QString startName = QStringLiteral("sensorsSetup_startCalibration");
    QVERIFY2(visibleItem(startName), "Start button not shown on the ready screen");
    QVERIFY2(!dialogVisible({}), "A confirmation dialog was shown");
    QVERIFY2(clickButton(startName), "Failed to click Start");
}

void PX4SensorsItems::verifySide(const Side& side, SideState state) const
{
    (void) verifyProperty(QLatin1StringView(side.objectName), "calState", static_cast<int>(state), QStringLiteral("side state"));
}

void PX4SensorsItems::verifyAllSides(SideState state) const
{
    for (const Side& side : kSides) {
        QVERIFY_NO_FAILURE(verifySide(side, state));
    }
}

void PX4SensorsItems::verifyStage(const Side& side, bool rotating) const
{
    const QString stageName = QStringLiteral("sensorsCal_stage");
    const QString context = QLatin1StringView(side.objectName);
    QVERIFY(verifyProperty(stageName, "side", QString(QLatin1StringView(side.stageSide)), context));
    QVERIFY(verifyProperty(stageName, "rotating", rotating, context));
    QVERIFY(verifyProperty(stageName, "instruction", rotating ? QStringLiteral("Rotate") : QStringLiteral("Hold still"), context));
}

void PX4SensorsItems::verifyCounter(const QString& text) const
{
    (void) verifyText(QStringLiteral("sensorsCal_counter"), text, QStringLiteral("calibration panel"));
}

void PX4SensorsItems::verifyHidden(const QString& objectName) const
{
    (void) verifyVisibility(objectName, false, QStringLiteral("Sensors page"));
}

QString PX4SensorsItems::rowStatus(const QString& row) const
{
    const QQuickItem* const status = visibleItem(QStringLiteral("sensors_status_") + row, 0);
    return status ? status->property("text").toString() : QString();
}
