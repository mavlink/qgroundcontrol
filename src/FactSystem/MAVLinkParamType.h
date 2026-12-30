#pragma once

#include "FactMetaData.h"
#include "MAVLinkEnums.h"

/// Converts between the MAVLink type of a parameter and the type of its fact. Unsupported types become 32-bit integers.
namespace MAVLinkParamType {

MAV_PARAM_TYPE fromFactType(FactMetaData::ValueType_t factType);
FactMetaData::ValueType_t toFactType(MAV_PARAM_TYPE mavType);

}  // namespace MAVLinkParamType
