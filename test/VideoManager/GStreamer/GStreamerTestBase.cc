#include "GStreamerTestBase.h"

#include <QtCore/QRegularExpression>

#include "GStreamer.h"
#include "GStreamerLogging.h"
#include "GStreamerTestHelpers.h"

void GStreamerTestBase::initTestCase()
{
    UnitTest::initTestCase();

    GStreamer::redirectGLibLogging();
    if (GstTest::initGStreamer().isEmpty()) {
        QVERIFY2(GStreamer::completeInit(), "GStreamer::completeInit() failed");
    }
}

void GStreamerTestBase::init()
{
    GSTTEST_REQUIRE_GSTREAMER();

    UnitTest::init();

    ignoreLogMessage("Video.GStreamer.GStreamerLogging", QtCriticalMsg, GstTest::glibTypeRegistrationCriticals());
    // Outside Linux, the offscreen platform plugin has no OpenGL to offer when a receiver first asks for a context.
    ignoreLogMessage("default", QtWarningMsg, QRegularExpression(QStringLiteral("^This plugin does not support createPlatformOpenGLContext")));
}
