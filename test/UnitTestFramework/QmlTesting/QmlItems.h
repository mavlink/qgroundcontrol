#pragma once

#include <QtCore/QList>
#include <QtCore/QPointer>
#include <QtCore/QRectF>
#include <QtCore/QString>
#include <QtCore/QVariant>

#include "TestTimeout.h"

class QQuickItem;
class QQuickWindow;

/// Finds, operates and checks the items of a window by their objectName. Every call looks its item up again, so a Loader
/// may replace what it shows between two calls. The base of the QML test classes, and of helpers for one part of the UI.
class QmlItems
{
public:
    QmlItems() = default;

    /// The items from \a root down. With a \a scopeName, only those of the visible item of that name below it, which is
    /// also looked up again for each call.
    explicit QmlItems(QQuickItem* root, const QString& scopeName = {});

    /// Searches the visual tree, including Repeater delegates and hidden items.
    static QQuickItem* findItem(QQuickItem* root, const QString& objectName);

    /// Finds a visible QQuickItem by objectName in the visual tree, polling with
    /// 50ms intervals up to timeoutMs. Returns nullptr if not found within the timeout.
    static QQuickItem* findVisibleItem(QQuickItem* root, const QString& objectName, int timeoutMs = TestTimeout::mediumMs());

    /// Whether every Loader that holds \a item has finished. An asynchronous Loader shows its content while bindings
    /// are still being evaluated and before its onLoaded handler has run.
    static bool isItemLoaded(const QQuickItem* item);

    /// The bounds of \a item in window coordinates.
    static QRectF sceneRect(const QQuickItem* item);

    /// Wait until \a item can take mouse input: it is loaded, and its scene position has settled (positioners and
    /// animations may still move an item that has just become visible). clickButton() and clickItemFraction() do this
    /// themselves; call it before a dragMouse() that starts on an item. Fails the test if the item is destroyed.
    static bool waitForItemReady(QQuickItem* item, const QString& objectName);

    /// Null once the root item is gone
    QQuickWindow* window() const;

    /// The item that the lookups start from; null while there is none
    QQuickItem* scopeItem() const;

    /// The visible item \a objectName, waiting up to \a timeoutMs for it. Null, without failing the test, if there is none.
    QQuickItem* visibleItem(const QString& objectName, int timeoutMs = TestTimeout::mediumMs()) const;

    /// Click the visible QQuickItem with \a objectName.
    /// Waits for the item's scene position to settle before clicking and fails
    /// the test if the click point lies outside the window. Returns false if
    /// the item cannot be found or cannot be clicked.
    bool clickButton(const QString& objectName) const;

    /// Click the visible QQuickItem with \a objectName at a fractional position
    /// within the item ((0.5, 0.5) is the center). Returns false if the item
    /// cannot be found.
    bool clickItemFraction(const QString& objectName, qreal fractionX, qreal fractionY) const;

    /// Find an item that may live in a virtualized view (ListView/TableView/
    /// TreeView) inside the flickable with \a flickableObjectName. Virtualized
    /// delegates only exist near the viewport, so this steps the flickable
    /// through its content range until the item instantiates, then scrolls it
    /// into view. Returns nullptr if the item never appears.
    QQuickItem* findVisibleItemScrolled(const QString& objectName, const QString& flickableObjectName) const;

    /// Convenience: findVisibleItemScrolled() followed by clickButton().
    bool clickButtonScrolled(const QString& objectName, const QString& flickableObjectName) const;

    /// Scroll the QQuickFlickable identified by \a flickableObjectName, which may be outside the scope, so that
    /// \a item's centre is fully visible inside the flickable. Fails the test
    /// and returns false if the item never settles inside the flickable's
    /// clickable region; returns false without failing if \a item is null or
    /// the flickable cannot be found.
    bool scrollIntoView(QQuickItem* item, const QString& flickableObjectName) const;

    /// Whether the top of \a item, which may be taller than the flickable, is inside the flickable's viewport
    bool isTopInView(const QQuickItem* item, const QString& flickableObjectName) const;

    /// Drags \a button between two window positions in steps, as a hand does
    void dragMouse(const QPoint& from, const QPoint& to, Qt::MouseButton button = Qt::LeftButton, Qt::KeyboardModifiers modifiers = Qt::NoModifier) const;

    /// Wait up to \a timeoutMs for a QGCPopupDialog whose title contains
    /// \a titleSubstring to become visible. Matches against the dialog title
    /// label (objectName "popupDialog_title"). Dialogs belong to the window, whatever the scope.
    bool waitForDialog(const QString& titleSubstring, int timeoutMs = TestTimeout::mediumMs()) const;

    /// Returns true if a QGCPopupDialog whose title contains \a titleSubstring
    /// is currently visible. Does not wait — use to assert a dialog is absent.
    bool dialogVisible(const QString& titleSubstring) const;

    /// Wait up to \a timeoutMs for the popup dialog accept button to become
    /// visible, then click it. Returns false if the button never appears.
    bool acceptDialog(int timeoutMs = TestTimeout::mediumMs()) const;

    /// Wait up to \a timeoutMs for the popup dialog reject button to become
    /// visible, then click it. Returns false if the button never appears.
    bool rejectDialog(int timeoutMs = TestTimeout::mediumMs()) const;

    /// Verify a property of a visible item found by \a objectName,
    /// waiting up to TestTimeout::mediumMs() for bindings to settle. Fails the test if the
    /// item is missing, the property does not exist, or the value never matches.
    /// \a context is prepended to failure messages.
    bool verifyProperty(const QString& objectName, const char* propertyName, const QVariant& expectedValue, const QString& context) const;

    bool verifyEnabled(const QString& objectName, bool expectedEnabled, const QString& context) const;
    /// The primary (highlight) state of a button
    bool verifyPrimary(const QString& objectName, bool expectedPrimary, const QString& context) const;
    bool verifyChecked(const QString& objectName, bool expectedChecked, const QString& context) const;
    bool verifyText(const QString& objectName, const QString& expectedText, const QString& context) const;

    /// Verify that an item found by \a objectName is present-and-visible
    /// (\a expectedVisible true) or absent/hidden (false), waiting up to
    /// TestTimeout::mediumMs(). Fails the test on mismatch.
    bool verifyVisibility(const QString& objectName, bool expectedVisible, const QString& context) const;

protected:
    /// Shared click implementation: waits until the item is ready, verifies the
    /// click point is inside the window, then clicks. Fails the test
    /// and returns false if the point never lands inside the window.
    static bool _clickItemAt(QQuickItem* item, qreal fractionX, qreal fractionY, const QString& objectName);

    /// The names of the items in the window's view, for a failure dump; empty without a window
    QString itemsInView() const;

    /// Saves a picture of the window under the temporary directory, which CI uploads with the test results
    void saveFailureScreenshot(const QString& suiteName) const;

    QPointer<QQuickItem> _rootItem;

private:
    /// Everything in the window, for what a scope leaves out: dialogs, and the flickable around it
    QmlItems _windowItems() const;

    QString _scopeName;
};
