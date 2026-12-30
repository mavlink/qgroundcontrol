#pragma once

#include <memory>

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QUrl>
#include <QtCore/QVariantMap>
#include <QtQml/QQmlContext>

class QQmlComponent;

namespace TestFixtures {

/// Makes objects of QML in the engine the suite shares, UnitTest::sharedQmlEngine().
class QmlFactory
{
public:
    /// @param context Gives the QML the names it takes from the QML around it. Without one it has only its own.
    explicit QmlFactory(QQmlContext* context = nullptr)
        : _context(context)
    {}

    /// Null when the file makes nothing or no T, for the reason in lastError()
    template <typename T = QObject>
    std::unique_ptr<T> create(const QUrl& url, const QVariantMap& properties = {})
    {
        return _cast<T>(_create(url, properties));
    }

    /// The same for inline QML
    template <typename T = QObject>
    std::unique_ptr<T> create(const QByteArray& qml, const QVariantMap& properties = {})
    {
        return _cast<T>(_create(qml, properties));
    }

    const QString& lastError() const { return _lastError; }

private:
    std::unique_ptr<QObject> _create(const QUrl& url, const QVariantMap& properties);
    std::unique_ptr<QObject> _create(const QByteArray& qml, const QVariantMap& properties);
    std::unique_ptr<QObject> _create(QQmlComponent& component, const QVariantMap& properties);

    template <typename T>
    std::unique_ptr<T> _cast(std::unique_ptr<QObject> object)
    {
        T* const cast = qobject_cast<T*>(object.get());
        if (object && !cast) {
            _lastError = QStringLiteral("The QML makes a %1").arg(QString::fromLatin1(object->metaObject()->className()));
            return {};
        }
        (void) object.release();
        return std::unique_ptr<T>(cast);
    }

    QPointer<QQmlContext> _context;
    QString _lastError;
};

}  // namespace TestFixtures
