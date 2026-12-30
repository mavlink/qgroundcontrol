#include "QmlItemsTest.h"

#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <QtQuick/QQuickItem>
#include <QtTest/QTest>

UT_REGISTER_TEST(QmlItemsTest)

namespace {

/// Two pages with the same names in them, of which remake() replaces the first
constexpr const char* kPagesQml = R"(
import QtQuick

Row {
    id: root

    property int made: 0
    property int clickedPage: 0

    function remake() {
        firstPage.active = false
        firstPage.active = true
    }

    component Page: Rectangle {
        id: page

        property int number: 0

        width: 100
        height: 100

        Text {
            objectName: "title"
            text: "Page " + page.number
        }

        TapHandler { onTapped: root.clickedPage = page.number }
    }

    Loader {
        id: firstPage
        sourceComponent: Page {
            objectName: "firstPage"
            Component.onCompleted: number = ++root.made
        }
    }

    Page {
        objectName: "secondPage"
        number: 100
    }
}
)";

constexpr const char* kDialogQml = R"(
import QtQuick
import QtQuick.Controls

import QGroundControl

Item {
    readonly property bool namesResolve: mainWindow.allowViewSwitch() && globals.activeVehicle === null
    property bool accepted: false

    function ask() {
        QGroundControl.showMessageDialog(this, "Question", "Accept?", Dialog.Ok | Dialog.Cancel, () => accepted = true)
    }
}
)";

const QString kFirstPage = QStringLiteral("firstPage");
const QString kTitle = QStringLiteral("title");

}  // namespace

void QmlItemsTest::_recreatedPageIsFoundAgain()
{
    QQuickItem* const root = showQml(QByteArray(kPagesQml));
    QVERIFY(root);
    const QmlItems page(root, kFirstPage);
    const QPointer<QQuickItem> oldPage = page.scopeItem();
    QVERIFY(oldPage);
    QVERIFY(page.clickButton(kFirstPage));
    QTRY_COMPARE(root->property("clickedPage").toInt(), 1);

    QVERIFY(QMetaObject::invokeMethod(root, "remake"));
    QVERIFY(page.scopeItem());
    QVERIFY(page.scopeItem() != oldPage);
    QVERIFY(page.verifyText(kTitle, QStringLiteral("Page 2"), QStringLiteral("new page")));
    QVERIFY(page.clickButton(kFirstPage));
    QTRY_COMPARE(root->property("clickedPage").toInt(), 2);
    QTRY_VERIFY(!oldPage);
}

void QmlItemsTest::_verifyFollowsRecreatedItem()
{
    QQuickItem* const root = showQml(QByteArray(kPagesQml));
    QVERIFY(root);
    const QmlItems page(root, kFirstPage);
    QQuickItem* const original = page.scopeItem();
    QVERIFY(original);

    // The hidden page reports the expected title one event loop pass before its replacement appears.
    QTimer::singleShot(0, root, [root, original] {
        original->setVisible(false);
        QVERIFY(original->setProperty("number", 2));
        QVERIFY(QMetaObject::invokeMethod(root, "remake", Qt::QueuedConnection));
    });
    QVERIFY(page.verifyText(kTitle, QStringLiteral("Page 2"), QStringLiteral("while waiting")));
    QCOMPARE(root->property("made").toInt(), 2);
}

void QmlItemsTest::_scopeLeavesOutOtherItems()
{
    QQuickItem* const root = showQml(QByteArray(kPagesQml));
    QVERIFY(root);
    const QmlItems second(root, QStringLiteral("secondPage"));
    QVERIFY(second.verifyText(kTitle, QStringLiteral("Page 100"), QStringLiteral("second page")));
    QVERIFY(!second.visibleItem(kFirstPage, 0));
    QVERIFY(visibleItem(kFirstPage, 0));

    // Nor does it look anywhere else once its item is hidden
    second.scopeItem()->setVisible(false);
    QVERIFY(!second.visibleItem(kTitle, 0));
}

void QmlItemsTest::_deletedRootFindsNothing()
{
    QVERIFY(showQml(QByteArray(kPagesQml)));
    const QmlItems items(_rootItem, kFirstPage);
    QVERIFY(items.visibleItem(kTitle, 0));

    closeQml();
    QVERIFY(!items.window());
    QVERIFY(!items.scopeItem());
    QVERIFY(!items.visibleItem(kTitle, 0));
    QTimer nextEvent;
    nextEvent.setSingleShot(true);
    nextEvent.start(0);
    QVERIFY(!items.clickButtonScrolled(kTitle, kFirstPage));
    QVERIFY2(nextEvent.isActive(), "A lookup on a deleted root must return without polling");
    QVERIFY(!items.dialogVisible({}));
}

void QmlItemsTest::_windowStandsInForMainWindow()
{
    QQuickItem* const item = showQml(QByteArray(kDialogQml));
    QVERIFY(item);
    QVERIFY(item->property("namesResolve").toBool());

    const QString title = QStringLiteral("Question");
    for (const bool accept : {false, true}) {
        QVERIFY(QMetaObject::invokeMethod(item, "ask"));
        QVERIFY(waitForDialog(title));
        QVERIFY(accept ? acceptDialog() : rejectDialog());
        QTRY_VERIFY(!dialogVisible(title));
        QCOMPARE(item->property("accepted").toBool(), accept);
    }
}
