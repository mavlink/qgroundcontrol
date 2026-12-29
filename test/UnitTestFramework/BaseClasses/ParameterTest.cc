#include "ParameterTest.h"

#include "Fact.h"
#include "ParameterManager.h"
#include "QGCLoggingCategory.h"
#include "Vehicle.h"

QGC_LOGGING_CATEGORY(ParameterTestLog, "Test.ParameterTest")

ParameterTest::ParameterTest(QObject* parent)
    : VehicleTest(parent)
{
    setWaitFor(WaitFor::Parameters);
}

ParameterManager* ParameterTest::parameterManager() const
{
    return _vehicle ? _vehicle->parameterManager() : nullptr;
}

Fact* ParameterTest::getFact(const QString& name, int componentId) const
{
    if (!parameterManager()) {
        qCWarning(ParameterTestLog) << "getFact: no parameter manager (vehicle not connected?)";
        return nullptr;
    }

    if (componentId < 0) {
        componentId = ParameterManager::defaultComponentId;
    }

    if (!parameterManager()->parameterExists(componentId, name)) {
        qCWarning(ParameterTestLog) << "getFact: parameter not found:" << name << "compId:" << componentId;
        return nullptr;
    }

    return parameterManager()->getParameter(componentId, name);
}

bool ParameterTest::parameterExists(const QString& name, int componentId) const
{
    if (!parameterManager()) {
        return false;
    }

    if (componentId < 0) {
        componentId = ParameterManager::defaultComponentId;
    }

    return parameterManager()->parameterExists(componentId, name);
}
