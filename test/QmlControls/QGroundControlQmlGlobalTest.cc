#include "QGroundControlQmlGlobalTest.h"

#include "MissionCommandTree.h"
#include "QGCVersionCheck.h"
#include "VideoManager.h"

void QGroundControlQmlGlobalTest::_applicationServices()
{
    const auto bindings = createQml(QByteArray(R"(
        import QtQml
        import QGroundControl

        Connections {
            target: QGroundControl
            readonly property MissionCommandTree commands: QGroundControl.missionCommandTree
            readonly property VideoManager video: QGroundControl.videoManager
            readonly property string stableVersion: QGroundControl.newStableVersion
            property int notifications: 0
            function onNewStableVersionChanged() { ++notifications }
        }
    )"));
    QVERIFY(bindings);
    QCOMPARE(bindings->property("commands").value<MissionCommandTree*>(), MissionCommandTree::instance());
    QCOMPARE(bindings->property("video").value<VideoManager*>(), VideoManager::instance());

    auto* const versions = QGCVersionCheck::instance();
    QCOMPARE(bindings->property("stableVersion").toString(), versions->newStableVersion());
    emit versions->newStableVersionChanged();
    QCOMPARE(bindings->property("notifications").toInt(), 1);
}

UT_REGISTER_TEST(QGroundControlQmlGlobalTest)
