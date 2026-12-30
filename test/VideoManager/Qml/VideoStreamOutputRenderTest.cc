#include "VideoStreamOutputRenderTest.h"

#include <memory>

#include <QtGui/QColor>
#include <QtGui/QImage>
#include <QtGui/QOpenGLContext>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickItemGrabResult>
#include <QtQuick/QQuickWindow>
#include <QtQuick/QSGRendererInterface>
#include <QtTest/QSignalSpy>

#include "QmlFactory.h"
#include "SettingsManager.h"
#include "VideoSettings.h"
#include "VideoStreamController.h"
#include "VideoTestHelpers.h"

namespace {

// A VideoStreamOutput that fills a square view, as VideoView's does.
constexpr const char* kRenderedOutputQml = R"QML(
import QtQuick
import QGroundControl.VideoManager

Item {
    id: root

    property var stream

    width: 400
    height: 400

    VideoStreamOutput {
        objectName: "output"
        anchors.fill: parent
        stream: root.stream
    }
}
)QML";

bool drawnRed(const QColor& colour)
{
    return (colour.red() > 200) && (colour.green() < 60) && (colour.blue() < 60);
}

bool drawnBlue(const QColor& colour)
{
    return (colour.red() < 60) && (colour.green() < 60) && (colour.blue() > 200);
}

}  // namespace

void VideoStreamOutputRenderTest::_testPictureIsDrawnWhereFitted_data()
{
    // For frames of 64 × 48, whose top-left quadrant is red, in a view of 400 × 400: the ratio the picture is forced to
    // and the rotation set for it, the part of the view it then covers, and the corner its red quadrant is in.
    QTest::addColumn<int>("forced");
    QTest::addColumn<int>("rotation");
    QTest::addColumn<QRectF>("picture");
    QTest::addColumn<int>("redCorner");

    QTest::newRow("its own 4:3") << int(VideoSettings::AspectRatioAuto) << 0 << QRectF(0, 50, 400, 300) << int(Qt::TopLeftCorner);
    QTest::newRow("forced to 16:9") << int(VideoSettings::AspectRatio16x9) << 0 << QRectF(0, 87.5, 400, 225) << int(Qt::TopLeftCorner);
    QTest::newRow("forced to 1:1") << int(VideoSettings::AspectRatio1x1) << 0 << QRectF(0, 0, 400, 400) << int(Qt::TopLeftCorner);
    QTest::newRow("turned by 90") << int(VideoSettings::AspectRatioAuto) << 90 << QRectF(50, 0, 300, 400) << int(Qt::TopRightCorner);
    QTest::newRow("turned by 180") << int(VideoSettings::AspectRatioAuto) << 180 << QRectF(0, 50, 400, 300) << int(Qt::BottomRightCorner);
    QTest::newRow("turned by 270") << int(VideoSettings::AspectRatioAuto) << 270 << QRectF(50, 0, 300, 400) << int(Qt::BottomLeftCorner);
    QTest::newRow("forced to 16:9, turned by 90") << int(VideoSettings::AspectRatio16x9) << 90 << QRectF(87.5, 0, 225, 400) << int(Qt::TopRightCorner);
}

void VideoStreamOutputRenderTest::_testPictureIsDrawnWhereFitted()
{
    QFETCH(int, forced);
    QFETCH(int, rotation);
    QFETCH(QRectF, picture);
    QFETCH(int, redCorner);

    VideoSettings* const videoSettings = SettingsManager::instance()->videoSettings();
    VideoTestHelpers::FactRestorer facts;
    facts.set(videoSettings->videoSource(), QString(VideoSettings::videoSourceUDPH264));
    facts.set(videoSettings->forcedAspectRatio(), forced);
    facts.set(videoSettings->videoRotation(), rotation);
    VideoStreamController stream(VideoStreamController::Role::Primary, videoSettings);
    auto* const receiver = new FakeVideoReceiver;
    stream.setReceiver(receiver);
    receiver->setDecoding(true);

    QQuickWindow window;
    if (QQuickWindow::sceneGraphBackend() == QLatin1String("software")) {
        QSKIP("Qt Quick renders in software here, which draws no video");
    }
#if QT_CONFIG(opengl)
    // Qt Quick aborts when the graphics API it is to render with doesn't start.
    QOpenGLContext openGl;
    if ((QQuickWindow::graphicsApi() == QSGRendererInterface::OpenGL) && !openGl.create()) {
        QSKIP("No OpenGL here: the offscreen platform has it only with an X display");
    }
#endif
    window.resize(400, 400);
    TestFixtures::QmlFactory engine;
    const std::unique_ptr<QQuickItem> view = engine.create<QQuickItem>(kRenderedOutputQml, {{QStringLiteral("stream"), QVariant::fromValue(&stream)}});
    QVERIFY2(view, qPrintable(engine.lastError()));
    view->setParentItem(window.contentItem());
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));

    // A frame whose top-left quadrant is red and the rest blue.
    VideoTestHelpers::showFrame(view->findChild<QQuickItem*>(QStringLiteral("output")), VideoTestHelpers::redTopLeftQuadrant());
    // The view as Qt Quick draws it into a texture, which Qt enlarges by the screen's scale. Not
    // QQuickWindow::grabWindow(): the offscreen platform's window isn't on screen, and on a desktop's X server its
    // picture often came back empty.
    QImage shown;
    const auto grab = [&view, &shown] {
        const QSharedPointer<QQuickItemGrabResult> result = view->grabToImage(QSize(400, 400));
        if (!result) {
            return false;
        }
        QSignalSpy readySpy(result.get(), &QQuickItemGrabResult::ready);
        if (!readySpy.wait(TestTimeout::shortMs())) {
            return false;
        }
        shown = result->image();
        return true;
    };
    const auto colourAt = [&shown](QPointF point) {
        const QPoint pixel = (point * shown.devicePixelRatio()).toPoint();
        return shown.pixelColor(pixel);
    };
    const auto quadrantCentre = [&picture](Qt::Corner corner) {
        const bool right = (corner == Qt::TopRightCorner) || (corner == Qt::BottomRightCorner);
        const bool lower = (corner == Qt::BottomLeftCorner) || (corner == Qt::BottomRightCorner);
        return picture.topLeft() + QPointF(picture.width() * (right ? 0.75 : 0.25), picture.height() * (lower ? 0.75 : 0.25));
    };
    QTRY_VERIFY_WITH_TIMEOUT(grab() && drawnRed(colourAt(quadrantCentre(static_cast<Qt::Corner>(redCorner)))), TestTimeout::mediumMs());

    for (const Qt::Corner corner : {Qt::TopLeftCorner, Qt::TopRightCorner, Qt::BottomLeftCorner, Qt::BottomRightCorner}) {
        QVERIFY2((corner == redCorner) || drawnBlue(colourAt(quadrantCentre(corner))), qPrintable(QStringLiteral("quadrant %1").arg(int(corner))));
    }

    // The picture reaches its edges, and nothing is drawn beyond them.
    constexpr qreal kMargin = 4;
    const QRectF viewRect(0, 0, 400, 400);
    const QRectF inside = picture.marginsRemoved(QMarginsF(kMargin, kMargin, kMargin, kMargin));
    const QRectF outside = picture.marginsAdded(QMarginsF(kMargin, kMargin, kMargin, kMargin));
    QCOMPARE(colourAt(inside.topLeft()).alpha(), 255);
    QCOMPARE(colourAt(inside.bottomRight()).alpha(), 255);
    const QPointF centre = picture.center();
    const QList<QPointF> beyond = {
        {centre.x(), outside.top()},
        {centre.x(), outside.bottom()},
        {outside.left(), centre.y()},
        {outside.right(), centre.y()},
    };
    for (const QPointF& point : beyond) {
        if (viewRect.contains(point)) {
            QCOMPARE(colourAt(point).alpha(), 0);
        }
    }
}

UT_REGISTER_TEST(VideoStreamOutputRenderTest)
