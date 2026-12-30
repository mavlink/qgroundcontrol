#pragma once

/// QGC MAVLink type aliases, constants, and MAVLink struct forward-declarations.
/// Include from headers that only need pointers/references to MAVLink structs;
/// include MAVLinkLib.h in the implementation TU to dereference them.

#include <cstdint>

struct QGCMAVLinkTypes
{
    typedef int FirmwareClass_t;
    typedef int VehicleClass_t;

    static constexpr VehicleClass_t VehicleClassGeneric = 0;  // Must match MAV_TYPE_GENERIC

    static constexpr uint8_t maxRcChannels = 18;

    /// MAV_CMD_PREFLIGHT_REBOOT_SHUTDOWN params 1-4 of ArduPilot's legacy form of
    /// REBOOT_SHUTDOWN_ACTION_REBOOT_TO_ROM_BOOTLOADER
    static constexpr float kApmLegacyRomBootloaderParam1 = 42;
    static constexpr float kApmLegacyRomBootloaderParam2 = 24;
    static constexpr float kApmLegacyRomBootloaderParam3 = 71;
    static constexpr float kApmLegacyRomBootloaderParam4 = 99;
};

#ifndef MAVLINK_MSG_PARAM_EXT_SET_FIELD_PARAM_VALUE_LEN
#define MAVLINK_MSG_PARAM_EXT_SET_FIELD_PARAM_VALUE_LEN 128
#endif

typedef struct __mavlink_message mavlink_message_t;
typedef struct __mavlink_command_ack_t mavlink_command_ack_t;
typedef struct __mavlink_command_long_t mavlink_command_long_t;
typedef struct __mavlink_obstacle_distance_t mavlink_obstacle_distance_t;
typedef struct __mavlink_camera_information_t mavlink_camera_information_t;
typedef struct __mavlink_battery_status_t mavlink_battery_status_t;
typedef struct __mavlink_camera_capture_status_t mavlink_camera_capture_status_t;
typedef struct __mavlink_camera_fov_status_t mavlink_camera_fov_status_t;
typedef struct __mavlink_param_ext_ack_t mavlink_param_ext_ack_t;
typedef struct __mavlink_param_ext_value_t mavlink_param_ext_value_t;
typedef struct __mavlink_camera_settings_t mavlink_camera_settings_t;
typedef struct __mavlink_storage_information_t mavlink_storage_information_t;
typedef struct __mavlink_camera_tracking_image_status_t mavlink_camera_tracking_image_status_t;
typedef struct __mavlink_video_stream_information_t mavlink_video_stream_information_t;
typedef struct __mavlink_video_stream_status_t mavlink_video_stream_status_t;
typedef struct __mavlink_high_latency2_t mavlink_high_latency2_t;
typedef struct __mavlink_event_t mavlink_event_t;
typedef struct __mavlink_request_event_t mavlink_request_event_t;
typedef struct param_union mavlink_param_union_t;
