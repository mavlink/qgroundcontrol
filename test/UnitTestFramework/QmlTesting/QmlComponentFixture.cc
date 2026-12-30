#include "QmlComponentFixture.h"

#include <QtQml/QQmlContext>
#include <QtQml/QQmlEngine>
#include <QtQuickTest/quicktest.h>
#include <QtTest/QTest>

#include "UnitTest.h"

QmlComponentFixture::QmlComponentFixture() = default;

QmlComponentFixture::~QmlComponentFixture() = default;

void QmlComponentFixture::_fail(const QString& reason)
{
    QTest::qFail(qPrintable(reason), __FILE__, __LINE__);
}

QQmlContext* QmlComponentFixture::_windowContext() const
{
    return _componentWindow ? qmlContext(_componentWindow.get()) : nullptr;
}

bool QmlComponentFixture::_openWindow(QSize size)
{
    if (!_componentWindow) {
        TestFixtures::QmlFactory factory;
        _componentWindow = factory.create<QQuickWindow>(QUrl(QStringLiteral("qrc:/unittest/QmlComponentWindow.qml")));
        if (!_componentWindow) {
            _fail(factory.lastError());
            return false;
        }
        _rootItem = _componentWindow->contentItem();
    }
    _componentWindow->resize(size);
    return true;
}

bool QmlComponentFixture::_waitForWindow()
{
    _componentWindow->show();
    if (!QTest::qWaitForWindowExposed(_componentWindow.get(), TestTimeout::mediumMs()) || !QQuickTest::qWaitForPolish(_componentWindow.get(), TestTimeout::mediumMs())) {
        _fail(QStringLiteral("The component's window did not show"));
        return false;
    }
    return true;
}

void QmlComponentFixture::closeQml()
{
    _items.clear();
    if (_componentWindow) {
        // Dialogs delete themselves later
        UnitTest::settleEventLoopForCleanup(1, 0);
        _componentWindow.reset();
    }
}
