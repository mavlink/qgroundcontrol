#include "PreFlightCheckModelTest.h"

#include <memory>

#include <QtCore/QMetaObject>

namespace {

constexpr const char* kModelQml = R"(
import QtQuick
import QGroundControl.Controls

PreFlightCheckModel {
    PreFlightCheckGroup { objectName: "first" }
    PreFlightCheckGroup { objectName: "second" }
}
)";

}  // namespace

void PreFlightCheckModelTest::_groupLocks_data()
{
    QTest::addColumn<bool>("enforceOrder");
    QTest::addColumn<bool>("prerequisitesPassed");
    QTest::addColumn<bool>("firstEnabled");
    QTest::addColumn<bool>("secondEnabled");

    // Neither group has passed, so with ordering enforced only the first can be worked on
    QTest::newRow("ordered") << true << true << true << false;
    QTest::newRow("unordered") << false << true << true << true;
    // Unmet prerequisites lock every group, whether or not ordering is enforced
    QTest::newRow("ordered, prerequisites pending") << true << false << false << false;
    QTest::newRow("unordered, prerequisites pending") << false << false << false << false;
}

void PreFlightCheckModelTest::_groupLocks()
{
    QFETCH(bool, enforceOrder);
    QFETCH(bool, prerequisitesPassed);
    QFETCH(bool, firstEnabled);
    QFETCH(bool, secondEnabled);

    const auto model = createQml(QByteArray(kModelQml), {{QStringLiteral("enforceOrder"), enforceOrder}, {QStringLiteral("prerequisitesPassed"), prerequisitesPassed}});
    QVERIFY(model);

    QVERIFY(QMetaObject::invokeMethod(model.get(), "updateGroupLocks"));

    const QObject* const first = model->findChild<QObject*>(QStringLiteral("first"));
    const QObject* const second = model->findChild<QObject*>(QStringLiteral("second"));
    QVERIFY(first);
    QVERIFY(second);
    QCOMPARE(first->property("enabled").toBool(), firstEnabled);
    QCOMPARE(second->property("enabled").toBool(), secondEnabled);
}

UT_REGISTER_TEST(PreFlightCheckModelTest)
