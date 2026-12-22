#pragma once

#include <functional>
#include <memory>
#include <utility>

#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QUrl>
#include <QtCore/QVariantMap>
#include <QtQml/QJSValue>
#include <QtQml/QQmlComponent>
#include <QtQml/QQmlEngine>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>
#include <QtQuickTest/quicktest.h>
#include <QtTest/QTest>

#include "ColoredSvgImageProvider.h"
#include "QGroundControlQmlGlobal.h"
#include "UnitTest.h"

namespace GPSTest {

/// A QML file in the source tree, for components tested from their source rather than the compiled module.
inline QUrl sourceQmlUrl(const QString& pathFromSrc)
{
    return QUrl::fromLocalFile(QFileInfo(QString::fromUtf8(__FILE__)).dir().filePath(QStringLiteral("../../../src/") + pathFromSrc));
}

/// Engine with the application QML modules and the colored SVG images QGC controls use.
class QmlEngine : public QQmlEngine
{
public:
    QmlEngine()
    {
        addImportPath(QStringLiteral("qrc:/qml"));
        addImageProvider(QLatin1String(ColoredSvgImageProvider::ProviderId), new ColoredSvgImageProvider());
    }

    /// Loads and creates a component; null on failure, with the reason in lastError().
    std::unique_ptr<QObject> create(const QUrl& url, const QVariantMap& properties = {})
    {
        QQmlComponent component(this, url);
        return _create(component, properties);
    }

    /// Creates inline QML; null on failure, with the reason in lastError().
    std::unique_ptr<QObject> create(const QByteArray& qml, const QVariantMap& properties = {})
    {
        QQmlComponent component(this);
        component.setData(qml, QUrl());
        return _create(component, properties);
    }

    QString lastError() const { return _lastError; }

private:
    std::unique_ptr<QObject> _create(QQmlComponent& component, const QVariantMap& properties)
    {
        if (!QTest::qWaitFor([&component]() { return !component.isLoading(); }, TestTimeout::mediumMs())) {
            _lastError = QStringLiteral("Component did not finish loading");
            return {};
        }
        std::unique_ptr<QObject> object(component.createWithInitialProperties(properties));
        _lastError = component.errorString();
        return object;
    }

    QString _lastError;
};

/// Stands in for the main window, which shows the message dialogs QML asks for: keeps the latest request to answer it.
class MessageDialog : public QObject
{
public:
    explicit MessageDialog(QQmlEngine& engine)
    {
        auto* const global = engine.singletonInstance<QGroundControlQmlGlobal*>(QStringLiteral("QGroundControl"), QStringLiteral("QGroundControl"));
        connect(global, &QGroundControlQmlGlobal::showMessageDialogRequested, this, [this](QObject*, const QString&, const QString& text, int, const QJSValue& accept) {
            _text = text;
            _accept = accept;
        });
    }

    bool open() const { return _accept.isCallable(); }
    QString text() const { return _text; }

    /// Answers OK; false when no dialog is open. Accepting can ask again.
    bool accept()
    {
        const QJSValue function = std::exchange(_accept, QJSValue());
        return function.isCallable() && !function.call().isError();
    }

    /// Answers Cancel; false when no dialog is open.
    bool cancel() { return std::exchange(_accept, QJSValue()).isCallable(); }

private:
    QString _text;
    QJSValue _accept;
};

/// A window for QML items tested outside the main window, for assertions that need layout, polish or rendering.
/// Declare it before the engine that creates the items, so the window outlives them.
class QmlWindowFixture
{
public:
    explicit QmlWindowFixture(int width = 640, int height = 800) { _window.resize(width, height); }

    QmlWindowFixture(const QmlWindowFixture&) = delete;
    QmlWindowFixture& operator=(const QmlWindowFixture&) = delete;

    QQuickWindow* window() { return &_window; }

    [[nodiscard]] bool waitForPolish() { return QQuickTest::qWaitForPolish(&_window, TestTimeout::mediumMs()); }

    /// The parent for items created inside the window, through their initial "parent" property.
    QQuickItem* contentItem() const { return _window.contentItem(); }

    /// Shows the window, holding @a item unless it already has a parent, and waits until the window is exposed.
    [[nodiscard]] bool show(QQuickItem* item = nullptr)
    {
        if (item && !item->parentItem()) {
            item->setParentItem(_window.contentItem());
        }
        _window.show();
        return QTest::qWaitForWindowExposed(&_window, TestTimeout::mediumMs());
    }

    /// Keyboard and focus tests also need the exposed window to accept input.
    [[nodiscard]] bool showActive(QQuickItem* item)
    {
        if (!item || !show(item)) {
            return false;
        }
        _window.requestActivate();
        return QTest::qWaitForWindowActive(&_window, TestTimeout::mediumMs());
    }

private:
    QQuickWindow _window;
};

/// Every item from @a root down, in tree order, that @a predicate accepts; includes Repeater delegates and hidden
/// items.
inline QList<QQuickItem*> findItems(QQuickItem* root, const std::function<bool(QQuickItem*)>& predicate)
{
    QList<QQuickItem*> found;
    if (!root) {
        return found;
    }
    if (predicate(root)) {
        found.append(root);
    }
    for (auto* child : root->childItems()) {
        found.append(findItems(child, predicate));
    }
    return found;
}

/// Includes visible Repeater delegates in display order.
inline QList<QQuickItem*> visibleItems(QQuickItem* root, const char* name)
{
    return findItems(root, [name](QQuickItem* item) { return item->isVisible() && item->objectName() == QLatin1StringView(name); });
}

inline void clickItem(QQuickItem* item)
{
    QVERIFY(item && item->window() && item->isVisible());
    QTest::mouseClick(item->window(), Qt::LeftButton, Qt::NoModifier, item->mapToScene(item->boundingRect().center()).toPoint());
}

inline void verifyItemsFit(QQuickItem* panel, const char* name)
{
    const auto items = visibleItems(panel, name);
    QVERIFY(!items.isEmpty());
    for (const auto* item : items) {
        const auto bounds = item->mapRectToItem(panel, item->boundingRect());
        QVERIFY2(bounds.width() > 0 && bounds.height() > 0 && bounds.left() >= -1 && bounds.right() <= panel->width() + 1, name);
    }
}

/// Verify that a visible label fits its allotted width and displays all of its text.
inline void verifyLabelFits(QQuickItem* panel, const QString& text, qreal width, bool expectWrap = false)
{
    const auto labels =
        findItems(panel, [&](QQuickItem* child) { return child->isVisible() && child->property("text").toString() == text && child->property("lineCount").isValid(); });
    QCOMPARE(labels.size(), 1);
    auto* label = labels.first();
    const auto bounds = label->mapRectToItem(panel, label->boundingRect());
    QVERIFY2(bounds.width() > 0 && bounds.left() >= -1 && bounds.right() <= width + 1, qPrintable(text));
    QVERIFY2(label->property("contentWidth").toReal() <= label->width() + 1, qPrintable(text));
    QVERIFY2(label->property("contentHeight").toReal() <= label->height() + 1, qPrintable(text));
    if (expectWrap) {
        QVERIFY2(label->property("lineCount").toInt() > 1, qPrintable(text));
    }
}

}  // namespace GPSTest
