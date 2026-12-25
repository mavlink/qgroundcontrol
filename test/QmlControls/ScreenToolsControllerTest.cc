#include "ScreenToolsControllerTest.h"

#include "ScreenToolsController.h"

void ScreenToolsControllerTest::_androidFontPointSize_data()
{
    QTest::addColumn<double>("screenDpi");
    QTest::addColumn<double>("densitySetting");
    QTest::addColumn<int>("pointSize");

    QTest::newRow("setting matches screen") << 320.0 << 320.0 << 14;
    QTest::newRow("7 inch 1280x800") << 216.0 << 213.0 << 14;
    QTest::newRow("screen reported slightly low") << 208.0 << 213.0 << 14;
    QTest::newRow("5.5 inch 1920x1080") << 400.0 << 480.0 << 12;
    QTest::newRow("setting far above screen") << 160.0 << 320.0 << 11;
    QTest::newRow("setting far below screen") << 320.0 << 160.0 << 14;
    QTest::newRow("no screen size") << 0.0 << 160.0 << 14;
}

void ScreenToolsControllerTest::_androidFontPointSize()
{
    QFETCH(double, screenDpi);
    QFETCH(double, densitySetting);
    QFETCH(int, pointSize);

    const double devicePixelRatio = densitySetting / 160.0;
    QCOMPARE(ScreenToolsController::androidFontPointSize(screenDpi / devicePixelRatio / 25.4), pointSize);
}

UT_REGISTER_TEST(ScreenToolsControllerTest)
