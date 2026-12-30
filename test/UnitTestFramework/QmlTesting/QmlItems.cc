#include "QmlItems.h"

#include <functional>

#include <QtCore/QDeadlineTimer>
#include <QtCore/QDir>
#include <QtCore/QRegularExpression>
#include <QtCore/QStringList>
#include <QtCore/QtMath>
#include <QtGui/QImage>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtTest/QTest>

#include "UnitTestBase.h"

namespace {

QQuickItem* findVisibleItemImmediate(QQuickItem* root, const QString& objectName)
{
    if (!root || !root->isVisible()) {
        return nullptr;
    }
    if (root->objectName() == objectName) {
        return root;
    }
    const auto children = root->childItems();
    for (auto* child : children) {
        if (auto* found = findVisibleItemImmediate(child, objectName)) {
            return found;
        }
    }
    return nullptr;
}

// Scene position of a point in an item, given as fractions of its size. Positioners lay out their children in a polish
// pass that has not necessarily run yet (e.g. layer switcher choices fading in inside a RightToLeft Row report the Row
// origin until polished), so flush pending polish up the ancestor chain first.
QPointF polishedScenePoint(QQuickItem* item, qreal fractionX, qreal fractionY)
{
    for (QQuickItem* ancestor = item; ancestor; ancestor = ancestor->parentItem()) {
        ancestor->ensurePolished();
    }
    return item->mapToScene(QPointF(item->width() * fractionX, item->height() * fractionY));
}

// Recursively search the visible item tree for an item with the given
// objectName whose "text" property contains the given substring. Used to
// locate a specific dialog by its title label.
QQuickItem* findVisibleItemWithText(QQuickItem* root, const QString& objectName, const QString& textSubstring)
{
    if (!root || !root->isVisible()) {
        return nullptr;
    }
    if (root->objectName() == objectName) {
        const QVariant textProp = root->property("text");
        if (textProp.isValid() && textProp.toString().contains(textSubstring)) {
            return root;
        }
    }
    const auto children = root->childItems();
    for (auto* child : children) {
        if (auto* found = findVisibleItemWithText(child, objectName, textSubstring)) {
            return found;
        }
    }
    return nullptr;
}

// Format a property value for failure messages: quote strings, otherwise use
// QVariant's string form ("true"/"false" for bools).
QString displayValue(const QVariant& value)
{
    if (value.typeId() == QMetaType::QString) {
        return QStringLiteral("'%1'").arg(value.toString());
    }
    return value.toString();
}

}  // namespace

QmlItems::QmlItems(QQuickItem* root, const QString& scopeName)
    : _rootItem(root)
    , _scopeName(scopeName)
{}

QQuickWindow* QmlItems::window() const
{
    return _rootItem ? _rootItem->window() : nullptr;
}

QQuickItem* QmlItems::scopeItem() const
{
    return _scopeName.isEmpty() ? _rootItem.data() : findVisibleItemImmediate(_rootItem, _scopeName);
}

QmlItems QmlItems::_windowItems() const
{
    const QQuickWindow* const shown = window();
    return QmlItems(shown ? shown->contentItem() : nullptr);
}

QQuickItem* QmlItems::findItem(QQuickItem* root, const QString& objectName)
{
    if (!root) {
        return nullptr;
    }
    if (root->objectName() == objectName) {
        return root;
    }
    const auto children = root->childItems();
    for (auto* child : children) {
        if (auto* found = findItem(child, objectName)) {
            return found;
        }
    }
    return nullptr;
}

QQuickItem* QmlItems::findVisibleItem(QQuickItem* root, const QString& objectName, int timeoutMs)
{
    return QmlItems(root).visibleItem(objectName, timeoutMs);
}

QQuickItem* QmlItems::visibleItem(const QString& objectName, int timeoutMs) const
{
    // A Loader can replace the scope, but a deleted root cannot come back.
    constexpr qint64 pollIntervalMs = 50;
    const QDeadlineTimer deadline(qMax(timeoutMs, 0));
    while (_rootItem) {
        if (QQuickItem* const item = findVisibleItemImmediate(scopeItem(), objectName)) {
            return item;
        }
        if (deadline.hasExpired()) {
            break;
        }
        QTest::qWait(static_cast<int>(qMin(pollIntervalMs, deadline.remainingTime())));
    }
    return nullptr;
}

bool QmlItems::clickButton(const QString& objectName) const
{
    QQuickItem* btn = visibleItem(objectName);
    if (!btn) {
        return false;
    }
    return _clickItemAt(btn, 0.5, 0.5, objectName);
}

bool QmlItems::isItemLoaded(const QQuickItem* item)
{
    for (const QQuickItem* parent = item->parentItem(); parent; parent = parent->parentItem()) {
        // A Loader adds its content to the scene while it creates it, and sets its item once that is done
        if (parent->inherits("QQuickLoader") && !parent->property("item").value<QObject*>()) {
            return false;
        }
    }
    return true;
}

bool QmlItems::waitForItemReady(QQuickItem* item, const QString& objectName)
{
    // Input at a stale position silently lands on the wrong item, so require the position to be identical across two
    // consecutive event-loop passes: animated reflows have finished then too.
    const QPointer<QQuickItem> guarded(item);
    QPointF lastPos(qQNaN(), qQNaN());
    const bool ready = UnitTestBase::waitForCondition(
        [&] {
            if (!guarded) {
                return true;  // Reported below
            }
            const QPointF pos = polishedScenePoint(guarded, 0.5, 0.5);
            const bool stable = (pos == lastPos);
            lastPos = pos;
            return stable && isItemLoaded(guarded);
        },
        TestTimeout::mediumMs(), QStringLiteral("%1 ready for input").arg(objectName));
    if (!guarded) {
        QTest::qFail(qPrintable(QStringLiteral("%1 destroyed while waiting until it is ready for input").arg(objectName)), __FILE__, __LINE__);
        return false;
    }
    return ready;  // waitForCondition has logged a timeout
}

bool QmlItems::_clickItemAt(QQuickItem* item, qreal fractionX, qreal fractionY, const QString& objectName)
{
    if (!waitForItemReady(item, objectName)) {
        return false;
    }

    // QTest::mouseClick warns and drops clicks outside the window (valid range is
    // 0..width-1 / 0..height-1); a centre exactly on the bottom edge is outside.
    // Fail loudly here instead of letting the dropped click surface as an
    // unrelated failure (or silent no-op) later in the test. Validate in
    // floating-point space and convert by truncation: rounding could push an
    // in-window position like x=799.6 in an 800px window to the invalid x=800.
    QQuickWindow* const shown = item->window();
    if (!shown) {
        QTest::qFail(qPrintable(QStringLiteral("%1 is in no window").arg(objectName)), __FILE__, __LINE__);
        return false;
    }
    const QPointF scenePos = polishedScenePoint(item, fractionX, fractionY);
    if (scenePos.x() < 0 || scenePos.x() >= shown->width() || scenePos.y() < 0 || scenePos.y() >= shown->height()) {
        QTest::qFail(qPrintable(QStringLiteral("%1 click point (%2, %3) is outside the window (%4x%5)")
                                    .arg(objectName)
                                    .arg(scenePos.x())
                                    .arg(scenePos.y())
                                    .arg(shown->width())
                                    .arg(shown->height())),
                     __FILE__, __LINE__);
        return false;
    }
    const QPoint clickPoint(qFloor(scenePos.x()), qFloor(scenePos.y()));

    QTest::mouseClick(shown, Qt::LeftButton, Qt::NoModifier, clickPoint);
    return true;
}

bool QmlItems::clickItemFraction(const QString& objectName, qreal fractionX, qreal fractionY) const
{
    // Fail loudly on nonsense fractions rather than silently clicking outside
    // the item (which would surface as an unrelated failure later in the test)
    if (!qIsFinite(fractionX) || !qIsFinite(fractionY) || (fractionX < 0) || (fractionX > 1) || (fractionY < 0) || (fractionY > 1)) {
        QTest::qFail(qPrintable(QStringLiteral("clickItemFraction: fractions out of [0,1]: (%1, %2)").arg(fractionX).arg(fractionY)), __FILE__, __LINE__);
        return false;
    }
    QQuickItem* item = visibleItem(objectName);
    if (!item) {
        return false;
    }
    return _clickItemAt(item, fractionX, fractionY, objectName);
}

QQuickItem* QmlItems::findVisibleItemScrolled(const QString& objectName, const QString& flickableObjectName) const
{
    const QPointer<QQuickItem> flickable = _windowItems().visibleItem(flickableObjectName);
    if (!flickable) {
        return nullptr;
    }

    // Fast path: delegate already instantiated somewhere in the visual tree
    QQuickItem* item = findVisibleItemImmediate(scopeItem(), objectName);
    if (item) {
        return scrollIntoView(item, flickableObjectName) ? item : nullptr;
    }

    // Virtualized delegates only exist for rows near the viewport. Step the
    // flickable through its content range to force the target row to instantiate.
    const double viewportHeight = flickable->height();
    if (viewportHeight <= 0) {
        return nullptr;  // not laid out yet: stepping cannot advance
    }
    // Iteration cap guards against content that grows as delegates instantiate
    constexpr int kMaxScrollSteps = 100;
    double y = 0;
    for (int step = 0; step < kMaxScrollSteps; step++, y += viewportHeight) {
        const double maxContentY = qMax(0.0, flickable->property("contentHeight").toDouble() - viewportHeight);
        const double clampedY = qMin(y, maxContentY);
        flickable->setProperty("contentY", clampedY);
        item = visibleItem(objectName, 100);
        if (!flickable) {
            return nullptr;
        }
        if (item) {
            return scrollIntoView(item, flickableObjectName) ? item : nullptr;
        }
        if (clampedY >= maxContentY) {
            break;
        }
    }
    return nullptr;
}

bool QmlItems::clickButtonScrolled(const QString& objectName, const QString& flickableObjectName) const
{
    if (!findVisibleItemScrolled(objectName, flickableObjectName)) {
        return false;
    }
    return clickButton(objectName);
}

QRectF QmlItems::sceneRect(const QQuickItem* item)
{
    return item->mapRectToScene(item->boundingRect());
}

void QmlItems::dragMouse(const QPoint& from, const QPoint& to, Qt::MouseButton button, Qt::KeyboardModifiers modifiers) const
{
    QQuickWindow* const shown = window();
    QVERIFY(shown);
    QTest::mousePress(shown, button, modifiers, from);
    constexpr int steps = 10;
    for (int i = 1; i <= steps; i++) {
        QTest::mouseMove(shown, from + (((to - from) * i) / steps));
    }
    QTest::mouseRelease(shown, button, modifiers, to);
}

bool QmlItems::dialogVisible(const QString& titleSubstring) const
{
    return findVisibleItemWithText(_windowItems().scopeItem(), QStringLiteral("popupDialog_title"), titleSubstring) != nullptr;
}

bool QmlItems::waitForDialog(const QString& titleSubstring, int timeoutMs) const
{
    return UnitTestBase::waitForCondition([this, &titleSubstring] { return dialogVisible(titleSubstring); }, timeoutMs, QStringLiteral("dialog '%1'").arg(titleSubstring));
}

bool QmlItems::acceptDialog(int timeoutMs) const
{
    const QString buttonName = QStringLiteral("popupDialog_acceptButton");
    const QmlItems items = _windowItems();
    return items.visibleItem(buttonName, timeoutMs) && items.clickButton(buttonName);
}

bool QmlItems::rejectDialog(int timeoutMs) const
{
    const QString buttonName = QStringLiteral("popupDialog_rejectButton");
    const QmlItems items = _windowItems();
    return items.visibleItem(buttonName, timeoutMs) && items.clickButton(buttonName);
}

bool QmlItems::verifyEnabled(const QString& objectName, bool expectedEnabled, const QString& context) const
{
    return verifyProperty(objectName, "enabled", expectedEnabled, context);
}

bool QmlItems::verifyVisibility(const QString& objectName, bool expectedVisible, const QString& context) const
{
    const bool result = UnitTestBase::waitForCondition(
        [this, objectName, expectedVisible] { return (visibleItem(objectName, 0) != nullptr) == expectedVisible; }, TestTimeout::mediumMs(),
        QStringLiteral("%1 %2").arg(objectName, expectedVisible ? QStringLiteral("visible") : QStringLiteral("absent")));
    if (!result) {
        QTest::qFail(
            qPrintable(QStringLiteral("%1: %2 expected %3").arg(context, objectName, expectedVisible ? QStringLiteral("visible") : QStringLiteral("absent"))), __FILE__, __LINE__);
    }
    return result;
}

bool QmlItems::verifyPrimary(const QString& objectName, bool expectedPrimary, const QString& context) const
{
    return verifyProperty(objectName, "primary", expectedPrimary, context);
}

bool QmlItems::verifyChecked(const QString& objectName, bool expectedChecked, const QString& context) const
{
    return verifyProperty(objectName, "checked", expectedChecked, context);
}

bool QmlItems::verifyText(const QString& objectName, const QString& expectedText, const QString& context) const
{
    return verifyProperty(objectName, "text", expectedText, context);
}

bool QmlItems::isTopInView(const QQuickItem* item, const QString& flickableObjectName) const
{
    const QQuickItem* const flickable = _windowItems().visibleItem(flickableObjectName);
    if (!item || !flickable) {
        return false;
    }
    const qreal top = item->mapToItem(flickable, QPointF()).y();
    return (top >= 0) && (top < flickable->height());
}

bool QmlItems::scrollIntoView(QQuickItem* item, const QString& flickableObjectName) const
{
    const QPointer<QQuickItem> guardedItem(item);
    const QPointer<QQuickWindow> shown = window();
    if (!item || !shown) {
        return false;
    }

    QQuickItem* flickable = _windowItems().visibleItem(flickableObjectName);
    if (!flickable) {
        return false;
    }

    // Scroll until the item's centre sits inside the flickable's clickable region
    // and stays there. A single scroll is not enough: expand/collapse reflows and
    // pending polish passes can shift content after contentY is applied (a row that
    // was centred can end up hanging past the window edge where clicks are dropped).
    // Each poll flushes polish, re-checks containment, and re-issues the scroll if
    // the item has drifted out again; success requires the centre to be stable in
    // the clickable region across two consecutive event-loop passes.
    //
    // The clickable region is the viewport clipped to the window, inset by 1px
    // because QRectF::contains includes edges: a centre exactly on the window's
    // bottom edge (y == height) maps to a click outside the window's valid
    // 0..height-1 range.
    const QPointer<QQuickItem> guardedFlickable(flickable);
    QPointF lastCenter(qQNaN(), qQNaN());
    const bool settled = UnitTestBase::waitForCondition(
        [&] {
            if (!guardedItem || !guardedFlickable || !shown) {
                return false;
            }
            for (QQuickItem* ancestor = guardedItem; ancestor; ancestor = ancestor->parentItem()) {
                ancestor->ensurePolished();
            }
            const QPointF sceneCenter = guardedItem->mapToScene(QPointF(guardedItem->width() / 2, guardedItem->height() / 2));
            const QRectF flickableViewport(guardedFlickable->mapToScene(QPointF(0, 0)), QSizeF(guardedFlickable->width(), guardedFlickable->height()));
            const QRectF windowRect(0, 0, shown->width(), shown->height());
            const QRectF clickableViewport = flickableViewport.intersected(windowRect).adjusted(1, 1, -1, -1);

            const bool stable = (sceneCenter == lastCenter);
            lastCenter = sceneCenter;
            if (clickableViewport.contains(sceneCenter)) {
                return stable;
            }

            // mapToItem gives a viewport-relative position (already offset by contentY).
            // Add current contentY to get the absolute content-space position, then
            // target a contentY that centres the item in the flickable.
            const QPointF itemInFlickable = guardedItem->mapToItem(guardedFlickable, QPointF(0, 0));
            const double currentContentY = guardedFlickable->property("contentY").toDouble();
            const double absoluteY = itemInFlickable.y() + currentContentY;
            const double targetY = absoluteY + guardedItem->height() / 2.0 - guardedFlickable->height() / 2.0;
            const double maxContentY = guardedFlickable->property("contentHeight").toDouble() - guardedFlickable->height();
            guardedFlickable->setProperty("contentY", qBound(0.0, targetY, qMax(0.0, maxContentY)));
            return false;
        },
        TestTimeout::shortMs(), QStringLiteral("scrollIntoView settled"));
    if (!settled) {
        // Record a test failure (as the pre-refactor QTRY_VERIFY_WITH_TIMEOUT did)
        // rather than letting a click on a still-clipped item surface as a
        // harder-to-diagnose failure later in the test.
        QTest::qFail(qPrintable(QStringLiteral("scrollIntoView: item never settled inside flickable %1").arg(flickableObjectName)), __FILE__, __LINE__);
        return false;
    }
    return true;
}

bool QmlItems::verifyProperty(const QString& objectName, const char* propertyName, const QVariant& expectedValue, const QString& context) const
{
    // Item discovery is as asynchronous as state propagation (view transitions,
    // Loaders); poll for the item with the same ceiling as the state check.
    // visibleItem returns immediately once the item exists.
    QPointer<QQuickItem> item = visibleItem(objectName);
    if (!item) {
        QTest::qFail(qPrintable(QStringLiteral("%1: item not found: %2").arg(context, objectName)), __FILE__, __LINE__);
        return false;
    }

    // An invalid QVariant silently converts to false/"", which would make a
    // false/empty expected value pass vacuously on an item without the property.
    if (!item->property(propertyName).isValid()) {
        QTest::qFail(qPrintable(QStringLiteral("%1: %2 has no '%3' property").arg(context, objectName, QLatin1String(propertyName))), __FILE__, __LINE__);
        return false;
    }

    // State changes propagate through bindings; allow them to settle. They can also have a Loader make the item anew.
    const auto matches = [&] {
        if (!item || !item->isVisible()) {
            item = visibleItem(objectName, 0);
        }
        return item && (item->property(propertyName) == expectedValue);
    };
    if (!UnitTestBase::waitForCondition(
            matches, TestTimeout::mediumMs(), QStringLiteral("%1 %2 == %3").arg(objectName, QLatin1String(propertyName), displayValue(expectedValue)))) {
        QTest::qFail(qPrintable(QStringLiteral("%1: %2 expected %3=%4 but was %5")
                                    .arg(context, objectName, QLatin1String(propertyName), displayValue(expectedValue),
                                         item ? displayValue(item->property(propertyName)) : QStringLiteral("<item not visible>"))),
                     __FILE__, __LINE__);
        return false;
    }
    return true;
}

QString QmlItems::itemsInView() const
{
    const QQuickWindow* const shown = window();
    if (!shown) {
        return {};
    }
    const QRectF windowRect(QPointF(), shown->size());
    QStringList names;
    const std::function<void(const QQuickItem*)> addVisible = [&](const QQuickItem* item) {
        if (!item->isVisible()) {
            return;
        }
        if (!item->objectName().isEmpty() && windowRect.intersects(sceneRect(item))) {
            names.append(item->objectName());
        }
        const QList<QQuickItem*> children = item->childItems();
        for (const QQuickItem* const child : children) {
            addVisible(child);
        }
    };
    addVisible(shown->contentItem());
    return names.join(QStringLiteral(", "));
}

void QmlItems::saveFailureScreenshot(const QString& suiteName) const
{
    QQuickWindow* const shown = window();
    if (!shown) {
        return;
    }
    QString name = QStringLiteral("%1_%2").arg(suiteName, QString::fromUtf8(QTest::currentTestFunction()));
    if (const char* const row = QTest::currentDataTag()) {
        name += QLatin1Char('_') + QString::fromUtf8(row);
    }
    const QRegularExpression unsafeCharacters(QStringLiteral("[^A-Za-z0-9_.-]+"));
    name.replace(unsafeCharacters, QStringLiteral("-"));

    const QDir dir(QDir::temp().filePath(QStringLiteral("failure-screenshots")));
    const QString path = dir.filePath(name + QStringLiteral(".png"));
    if (dir.mkpath(QStringLiteral(".")) && shown->grabWindow().save(path)) {
        qCWarning(UnitTestLog).noquote() << "Screenshot of the failed test:" << path;
    } else {
        qCWarning(UnitTestLog).noquote() << "Could not save a screenshot of the failed test to" << path;
    }
}
