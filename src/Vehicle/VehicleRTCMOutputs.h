#pragma once

class RTCMMAVLink;

namespace VehicleRTCMOutputs {

/// Resolve the selected live vehicles and their primary links on each submission.
void bind(RTCMMAVLink* sender);

}  // namespace VehicleRTCMOutputs
