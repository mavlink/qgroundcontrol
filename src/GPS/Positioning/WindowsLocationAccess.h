#pragma once

/// Whether the Windows privacy settings deny this application the device's location. Returns at once and never prompts,
/// unlike starting Qt's location source, which blocks the calling thread until Windows answers the access request.
[[nodiscard]] bool windowsLocationDenied();
