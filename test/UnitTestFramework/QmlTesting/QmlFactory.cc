#include "QmlFactory.h"

#include <QtQml/QQmlComponent>
#include <QtTest/QTest>

#include "UnitTest.h"

namespace TestFixtures {

std::unique_ptr<QObject> QmlFactory::_create(const QUrl& url, const QVariantMap& properties)
{
    QQmlComponent component(UnitTest::sharedQmlEngine(), url);
    return _create(component, properties);
}

std::unique_ptr<QObject> QmlFactory::_create(const QByteArray& qml, const QVariantMap& properties)
{
    QQmlComponent component(UnitTest::sharedQmlEngine());
    // In the resources, so that paths such as /res/gear-black.svg lead to the application's files
    component.setData(qml, QUrl(QStringLiteral("qrc:/unittest/Inline.qml")));
    return _create(component, properties);
}

std::unique_ptr<QObject> QmlFactory::_create(QQmlComponent& component, const QVariantMap& properties)
{
    if (!QTest::qWaitFor([&component] { return !component.isLoading(); }, TestTimeout::mediumMs())) {
        _lastError = QStringLiteral("Component did not finish loading");
        return {};
    }
    std::unique_ptr<QObject> object(component.createWithInitialProperties(properties, _context));
    _lastError = component.errorString();
    return object;
}

}  // namespace TestFixtures
