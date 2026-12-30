#pragma once

#include <memory>
#include <vector>

#include <QtCore/QObject>
#include <QtCore/QSize>
#include <QtCore/QUrl>
#include <QtCore/QVariantMap>
#include <QtQuick/QQuickItem>
#include <QtQuick/QQuickWindow>

#include "QmlFactory.h"
#include "QmlItems.h"

/// Makes one QML component with the properties a test gives it, without the rest of the UI.
/// The base of QmlComponentTest and QmlVehicleTest.
class QmlComponentFixture : public QmlItems
{
public:
    QmlComponentFixture();
    ~QmlComponentFixture();
    Q_DISABLE_COPY_MOVE(QmlComponentFixture)

    /// Makes an object without a window, from a file (QUrl) or inline QML (QByteArray), for the test function to keep.
    /// Null after failing the test.
    template <typename T = QObject, typename Source>
    std::unique_ptr<T> createQml(const Source& source, const QVariantMap& properties = {})
    {
        TestFixtures::QmlFactory factory(_windowContext());
        std::unique_ptr<T> object = factory.create<T>(source, properties);
        if (!object) {
            _fail(factory.lastError());
        }
        return object;
    }

    /// Makes an item in a window, and waits until that shows. The window stands in for MainWindow.qml, see
    /// QmlComponentWindow.qml; the inherited lookups search it, dialogs included. Null after failing the test.
    /// The item stays until cleanup(), for a picture of a failure: what it uses must live as long, or else the test
    /// calls closeQml() first.
    template <typename Source>
    QQuickItem* showQml(const Source& source, QVariantMap properties = {}, QSize size = {800, 600})
    {
        if (!_openWindow(size)) {
            return nullptr;
        }
        properties.insert(QStringLiteral("parent"), QVariant::fromValue(_rootItem.data()));
        std::unique_ptr<QQuickItem> item = createQml<QQuickItem>(source, properties);
        if (!item) {
            return nullptr;
        }
        _items.push_back(std::move(item));
        return _waitForWindow() ? _items.back().get() : nullptr;
    }

protected:
    /// Deletes the items of showQml(), then their window
    void closeQml();

private:
    static void _fail(const QString& reason);
    QQmlContext* _windowContext() const;
    bool _openWindow(QSize size);
    bool _waitForWindow();

    std::unique_ptr<QQuickWindow> _componentWindow;
    std::vector<std::unique_ptr<QQuickItem>> _items;
};
