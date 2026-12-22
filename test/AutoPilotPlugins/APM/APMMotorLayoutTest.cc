#include "APMMotorLayoutTest.h"

#include <cmath>
#include <optional>

#include <QtCore/QFile>
#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QList>
#include <QtCore/QMap>
#include <QtTest/QTest>

#include "APMMotorIdentificationController.h"

UT_REGISTER_TEST_LIGHTWEIGHT(APMMotorLayoutTest, TestLabel::Unit)

// SERVOn_FUNCTION value keyed by n. Named so QFETCH can take it.
using APMMotorIdServoFunctions = QMap<int, int>;

void APMMotorLayoutTest::_loadLayout_data()
{
    QTest::addColumn<int>("frameClass");
    QTest::addColumn<int>("frameType");
    QTest::addColumn<bool>("hasLayout");
    QTest::addColumn<QList<int>>("motorNumbers");
    QTest::addColumn<QList<int>>("testOrders");
    QTest::addColumn<QList<double>>("angles");

    QTest::newRow("quadX") << 1 << 1 << true << QList<int>{1, 4, 2, 3} << QList<int>{1, 2, 3, 4} << QList<double>{45, 135, 225, 315};
    QTest::newRow("quadPlus") << 1 << 0 << true << QList<int>{3, 1, 4, 2} << QList<int>{1, 2, 3, 4} << QList<double>{0, 90, 180, 270};
    QTest::newRow("quadBetaflightX") << 1 << 12 << true << QList<int>{2, 1, 3, 4} << QList<int>{1, 2, 3, 4} << QList<double>{45, 135, 225, 315};
    // The tail servo is test order 3, between the rear and front-left motors
    QTest::newRow("tri") << 7 << 0 << true << QList<int>{1, 4, 2} << QList<int>{1, 2, 4} << QList<double>{63.4, 180, 296.6};
    QTest::newRow("octaQuadStacked") << 4 << 1 << false << QList<int>{} << QList<int>{} << QList<double>{};
    // Both rear motors of a V-tail have no roll factor, so they can't be told apart on the diagram
    QTest::newRow("quadVTailSharedPosition") << 1 << 4 << false << QList<int>{} << QList<int>{} << QList<double>{};
    QTest::newRow("noFrame") << 0 << 0 << false << QList<int>{} << QList<int>{} << QList<double>{};
}

void APMMotorLayoutTest::_loadLayout()
{
    QFETCH(int, frameClass);
    QFETCH(int, frameType);
    QFETCH(bool, hasLayout);
    QFETCH(QList<int>, motorNumbers);
    QFETCH(QList<int>, testOrders);
    QFETCH(QList<double>, angles);

    const std::optional<APMMotorIdentificationController::Layout> layout = APMMotorIdentificationController::loadLayout(frameClass, frameType);
    QCOMPARE(layout.has_value(), hasLayout);
    if (!layout) {
        return;
    }

    QCOMPARE(layout->motorNumbers, motorNumbers);
    QCOMPARE(layout->testOrders, testOrders);
    QCOMPARE(layout->angles.count(), angles.count());
    for (int i = 0; i < angles.count(); i++) {
        QVERIFY2(std::abs(layout->angles[i] - angles[i]) < 0.1, qPrintable(QStringLiteral("angle %1: %2").arg(i).arg(layout->angles[i])));
    }
}

// Every layout in the table either is rejected for motors sharing a position or can be drawn, pulsed and remapped
void APMMotorLayoutTest::_allLayoutsValid()
{
    QFile file(QStringLiteral(":/json/APMMotorLayouts.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonArray layouts = QJsonDocument::fromJson(file.readAll()).object().value(QStringLiteral("layouts")).toArray();
    QVERIFY(!layouts.isEmpty());

    int usableLayouts = 0;
    for (const QJsonValue& layoutValue : layouts) {
        const QJsonObject layoutObject = layoutValue.toObject();
        const int frameClass = layoutObject.value(QStringLiteral("class")).toInt();
        const int frameType = layoutObject.value(QStringLiteral("type")).toInt();
        const QByteArray frame = QStringLiteral("class %1 type %2").arg(frameClass).arg(frameType).toUtf8();

        const std::optional<APMMotorIdentificationController::Layout> layout = APMMotorIdentificationController::loadLayout(frameClass, frameType);
        if (!layout) {
            continue;
        }
        usableLayouts++;

        QVERIFY2(layout->motorNumbers.count() >= 3, frame.constData());
        QVERIFY2(layout->testOrders.count() == layout->motorNumbers.count(), frame.constData());
        QVERIFY2(layout->angles.count() == layout->motorNumbers.count(), frame.constData());
        for (int motor = 0; motor < layout->motorNumbers.count(); motor++) {
            QVERIFY2(APMMotorIdentificationController::motorFunction(layout->motorNumbers[motor]) != -1, frame.constData());
            QVERIFY2(layout->motorNumbers.count(layout->motorNumbers[motor]) == 1, frame.constData());
            QVERIFY2((motor == 0) || (layout->testOrders[motor] > layout->testOrders[motor - 1]), frame.constData());
        }
    }
    QVERIFY(usableLayouts > 0);
}

void APMMotorLayoutTest::_motorFunction()
{
    QCOMPARE(APMMotorIdentificationController::motorFunction(1), 33);
    QCOMPARE(APMMotorIdentificationController::motorFunction(8), 40);
    QCOMPARE(APMMotorIdentificationController::motorFunction(9), 82);
    QCOMPARE(APMMotorIdentificationController::motorFunction(12), 85);
    QCOMPARE(APMMotorIdentificationController::motorFunction(13), -1);

    for (int motorNumber = 1; motorNumber <= 12; motorNumber++) {
        QCOMPARE(APMMotorIdentificationController::motorNumberForFunction(APMMotorIdentificationController::motorFunction(motorNumber)), motorNumber);
    }
    QCOMPARE(APMMotorIdentificationController::motorNumberForFunction(0), -1);
    QCOMPARE(APMMotorIdentificationController::motorNumberForFunction(-1), -1);
}

void APMMotorLayoutTest::_remapServoFunctions_data()
{
    QTest::addColumn<QList<int>>("motorNumbers");
    QTest::addColumn<QList<int>>("selectedPositions");
    QTest::addColumn<QMap<int, int>>("servoFunctions");
    QTest::addColumn<QMap<int, int>>("expectedFunctions");

    // Motor N of a quad X is test order A-D: Motor1, Motor4, Motor2, Motor3
    const QList<int> quadXMotorNumbers{1, 4, 2, 3};
    const QList<int> firstTwoSwapped{1, 0, 2, 3};
    const QMap<int, int> quadServoFunctions{{1, 33}, {2, 34}, {3, 35}, {4, 36}, {5, 0}, {6, -1}, {9, 56}};

    QTest::newRow("correctOrder") << quadXMotorNumbers << QList<int>{0, 1, 2, 3} << quadServoFunctions << QMap<int, int>{};
    QTest::newRow("frontAndRearRightSwapped") << quadXMotorNumbers << firstTwoSwapped << quadServoFunctions << QMap<int, int>{{1, 36}, {4, 33}};
    QTest::newRow("rotatedOnePosition") << quadXMotorNumbers << QList<int>{1, 2, 3, 0} << quadServoFunctions << QMap<int, int>{{1, 36}, {2, 35}, {3, 33}, {4, 34}};
    QTest::newRow("motors9To12") << QList<int>{9, 10, 11, 12} << firstTwoSwapped << QMap<int, int>{{9, 82}, {10, 83}, {11, 84}, {12, 85}} << QMap<int, int>{{9, 83}, {10, 82}};
    // A motor without a SERVOn_FUNCTION value must not be confused with the GPIO output, which is -1
    QTest::newRow("unknownMotorNumber") << QList<int>{1, 13, 2, 3} << firstTwoSwapped << quadServoFunctions << QMap<int, int>{};
    QTest::newRow("noMotorOutputs") << quadXMotorNumbers << firstTwoSwapped << QMap<int, int>{{1, 0}, {2, 26}, {3, 70}, {6, -1}} << QMap<int, int>{};
}

// Each output takes the function of the motor which belongs at the position its motor spun at
void APMMotorLayoutTest::_remapServoFunctions()
{
    QFETCH(QList<int>, motorNumbers);
    QFETCH(QList<int>, selectedPositions);
    QFETCH(APMMotorIdServoFunctions, servoFunctions);
    QFETCH(APMMotorIdServoFunctions, expectedFunctions);

    QCOMPARE(APMMotorIdentificationController::remapServoFunctions(motorNumbers, selectedPositions, servoFunctions), expectedFunctions);
}
