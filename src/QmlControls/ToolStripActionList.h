#pragma once

#include <QtCore/QObject>
#include <QtQml/QQmlListProperty>
#include <QtQmlIntegration/QtQmlIntegration>

class ToolStripActionList : public QObject
{
    Q_OBJECT
    QML_ELEMENT
public:
    explicit ToolStripActionList(QObject* parent = nullptr);

    // clang-format off
    Q_PROPERTY(QQmlListProperty<QObject> model READ model NOTIFY modelChanged)
    // clang-format on

    QQmlListProperty<QObject> model();

signals:
    void modelChanged(void);

private:
    static void         append  (QQmlListProperty<QObject>* qmlListProperty, QObject* value);
    static qsizetype    count   (QQmlListProperty<QObject>* qmlListProperty);
    static QObject*     at      (QQmlListProperty<QObject>*, qsizetype index);
    static void         clear   (QQmlListProperty<QObject>* qmlListProperty);

    QList<QObject*> _objectList;
};
