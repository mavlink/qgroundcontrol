#pragma once

#include <QtCore/QObject>

#include "CompInfo.h"

class CompInfoEvents : public CompInfo
{
    Q_OBJECT

public:
    CompInfoEvents(uint8_t compId_, ComponentMetadataSource* source_, QObject* parent = nullptr);

    // Overrides from CompInfo
    void setJson(const QString& metadataJsonFileName) override;
};
