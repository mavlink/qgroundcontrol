#pragma once

#include <cstdint>
#include <memory>

#include <QtCore/QString>

class FTPManager;
class LinkInterface;
class ParameterMetaData;
class QJsonDocument;
struct VehicleStateContext;

/// Vehicle services used to fetch metadata and apply it to the corresponding components.
class ComponentMetadataSource
{
public:
    virtual ~ComponentMetadataSource() = default;

    virtual VehicleStateContext stateContext() = 0;
    virtual std::shared_ptr<LinkInterface> primaryLink() const = 0;
    virtual FTPManager* ftpManager() = 0;
    virtual bool expectsComponentMetadata() const = 0;
    virtual ParameterMetaData* loadParameterMetaData() const = 0;
    virtual void setEventsMetadata(uint8_t compId, const QString& fileName) = 0;
    virtual void setActuatorsMetadata(uint8_t compId, const QString& fileName, const QJsonDocument& metadata) = 0;
};
