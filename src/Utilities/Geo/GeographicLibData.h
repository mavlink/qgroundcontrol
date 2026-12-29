#pragma once

#include <memory>

#include <QtCore/QStringList>

class QTemporaryDir;

/// Copies the bundled data files @a resources to a temporary directory, because GeographicLib reads its models from the
/// file system only. Null, with a warning, when that fails.
[[nodiscard]] std::unique_ptr<const QTemporaryDir> unpackGeographicLibData(const QStringList& resources);
