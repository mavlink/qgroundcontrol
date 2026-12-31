#pragma once

#include <QtCore/QObject>

#include "CompInfo.h"

class Vehicle;

class CompInfoActuators : public CompInfo
{
    Q_OBJECT

public:
    CompInfoActuators(uint8_t compId_, Vehicle* vehicle_, QObject* parent = nullptr);

    // Overrides from CompInfo
    void setJson(const QString& metadataJsonFileName) override;

private:
};
