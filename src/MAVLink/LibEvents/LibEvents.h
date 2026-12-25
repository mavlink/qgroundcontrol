#pragma once

#include <cstdarg>
#include <cstdlib>

void qgc_events_debug_printf(const char* fmt, ...);
void qgc_events_parser_debug_printf(const char* fmt, ...);

#define LIBEVENTS_DEBUG_PRINTF qgc_events_debug_printf
#define LIBEVENTS_PARSER_DEBUG_PRINTF qgc_events_parser_debug_printf

// libevents requires MAVLink definitions before its headers.
// clang-format off
#include <MAVLinkLib.h>
#include "generated/events_generated.h"
#include "parse/health_and_arming_checks.h"
#include "protocol/receive.h"
// clang-format on
