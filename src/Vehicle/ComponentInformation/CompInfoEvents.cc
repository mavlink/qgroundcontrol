#include "CompInfoEvents.h"

#include "ComponentMetadataSource.h"

CompInfoEvents::CompInfoEvents(uint8_t compId_, ComponentMetadataSource* source_, QObject* parent)
    : CompInfo(COMP_METADATA_TYPE_EVENTS, compId_, source_, parent)
{}

void CompInfoEvents::setJson(const QString& metadataJsonFileName)
{
    if (source) {
        source->setEventsMetadata(compId, metadataJsonFileName);
    }
}
