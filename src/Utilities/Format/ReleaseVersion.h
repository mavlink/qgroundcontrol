#pragma once

#include <QtCore/QStringView>
#include <QtCore/QVersionNumber>

namespace ReleaseVersion {

/// Reads a leading major.minor.patch, ignoring any suffix. Returns a null version for invalid input.
[[nodiscard]] QVersionNumber fromNumber(QStringView number);

/// Reads a "v" prefixed version tag, allowing surrounding whitespace.
[[nodiscard]] QVersionNumber fromTag(QStringView tag);

/// A missing or invalid saved version counts as the first notice.
[[nodiscard]] bool isUnseen(const QVersionNumber& latest, const QVersionNumber& seen);

}  // namespace ReleaseVersion
