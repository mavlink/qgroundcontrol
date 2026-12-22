#include "SettingsPageWidthUITest.h"

#include <QtCore/QRegularExpression>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

UT_REGISTER_TEST(SettingsPageWidthUITest, TestLabel::Integration)

namespace {

constexpr int kHerelinkWidth = 731;
constexpr int kHerelinkHeight = 411;
constexpr qreal kWidthTolerancePx = 1;

}  // namespace

void SettingsPageWidthUITest::_testPagesFitHerelinkWidth()
{
    // Pages generated from *.SettingsUI.json that are always available
    const QStringList pageNames = {
        QStringLiteral("General"),         QStringLiteral("Fly View"),    QStringLiteral("Plan View"), QStringLiteral("ADSB Server"),
        QStringLiteral("Comm Links"),      QStringLiteral("App Logging"), QStringLiteral("Maps"),      QStringLiteral("GNSS Receiver"),
        QStringLiteral("RTK Corrections"), QStringLiteral("Remote ID"),   QStringLiteral("Telemetry"),
    };

    QVERIFY_NO_FAILURE(startUI());

    // MainWindowSavedState sets a minimum size that onscreen platforms enforce
    _window->setMinimumWidth(0);
    _window->setMinimumHeight(0);
    _window->resize(kHerelinkWidth, kHerelinkHeight);
    QTRY_COMPARE_WITH_TIMEOUT(_rootItem->width(), qreal(kHerelinkWidth), TestTimeout::shortMs());

    for (const QString& pageName : pageNames) {
        QVERIFY_NO_FAILURE(_verifyPageFits(pageName));
    }

    stopUI();
}

void SettingsPageWidthUITest::_verifyPageFits(const QString& pageName)
{
    QVERIFY(openSettingsPage(pageName));

    QQuickItem* const flickable = findVisibleItem(_rootItem, QStringLiteral("settingsPageFlickable"));
    QVERIFY2(flickable, "settingsPageFlickable not found");

    QTRY_VERIFY2_WITH_TIMEOUT(
        flickable->property("contentWidth").toReal() <= flickable->width() + kWidthTolerancePx,
        qPrintable(QStringLiteral("%1: contentWidth %2 exceeds flickable width %3").arg(pageName).arg(flickable->property("contentWidth").toReal()).arg(flickable->width())),
        TestTimeout::shortMs());

    // contentWidth is capped by construction, so also check no child is wider than the layout
    QQuickItem* const layout = findItem(_rootItem, QStringLiteral("settingsPageLayout"));
    QVERIFY2(layout, "settingsPageLayout not found");
    const qreal rightEdge = flickable->mapToScene(QPointF(flickable->width(), 0)).x();
    for (const QQuickItem* child : layout->childItems()) {
        if (!child->isVisible()) {
            continue;
        }
        const qreal childRight = child->mapToScene(QPointF(child->width(), 0)).x();
        QVERIFY2(childRight <= rightEdge + kWidthTolerancePx,
                 qPrintable(QStringLiteral("%1: %2 extends %3 px past the page")
                                .arg(pageName)
                                .arg(child->objectName().isEmpty() ? QStringLiteral("<unnamed child>") : child->objectName())
                                .arg(childRight - rightEdge)));
    }
}
