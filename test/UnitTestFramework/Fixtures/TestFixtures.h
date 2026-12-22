#pragma once

/// @file
/// @brief Convenience header that includes all test fixtures
///
/// Include this header to get access to all test fixtures:
/// - Coord namespace: origin(), zurich(), seattle(), waypointPath()
/// - NetworkReplyFixture, SingleInstanceLockFixture

#include "CoordFixtures.h"
#include "LocalHttpTestServer.h"
#include "RAIIFixtures.h"
