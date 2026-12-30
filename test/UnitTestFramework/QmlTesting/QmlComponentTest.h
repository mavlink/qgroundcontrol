#pragma once

#include "BaseClasses/VehicleTestManualConnect.h"
#include "QmlComponentFixture.h"
#include "UnitTest.h"

/// Adds QmlComponentFixture to a test base class
template <class Base>
class QmlComponentTestBase : public Base, public QmlComponentFixture
{
protected:
    using Base::Base;

    void cleanup() override
    {
        if (QTest::currentTestFailed()) {
            // Base::cleanup() comes too late for these
            saveFailureScreenshot(this->objectName());
            this->dumpFailureContextIfTestFailed(QStringLiteral("before the component is deleted"));
        }
        closeQml();
        Base::cleanup();
    }

    QString failureContextSummary() const override
    {
        const QString items = itemsInView();
        return Base::failureContextSummary() + (items.isEmpty() ? QString() : QStringLiteral("\nItems in view: %1").arg(items));
    }
};

/// Tests one QML component, with the properties the test gives it and in a window if it asks for one:
/// \code
///   QQuickItem* const slider = showQml(QByteArray("import QGroundControl.Controls\nQGCSlider { }"), {{"value", 5}});
///   QVERIFY(slider);
/// \endcode
/// Use QmlUITestBase for navigation, the layout of the whole window, and what a view does as it comes and goes.
class QmlComponentTest : public QmlComponentTestBase<UnitTest>
{
    Q_OBJECT

public:
    explicit QmlComponentTest(QObject* parent = nullptr)
        : QmlComponentTestBase(parent)
    {}
};

/// Tests one QML component of a vehicle, which the test connects with _connectMockLink() and the options it needs. The
/// component is deleted before the vehicle disconnects, as the view around it does in the application.
class QmlVehicleTest : public QmlComponentTestBase<VehicleTestManualConnect>
{
    Q_OBJECT

public:
    explicit QmlVehicleTest(QObject* parent = nullptr)
        : QmlComponentTestBase(parent)
    {}
};
