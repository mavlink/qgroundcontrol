#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>

namespace TestFixtures {

/// Write a file, which is created or replaced
/// @return true if all of @a data was written
bool writeFile(const QString& path, const QByteArray& data);

/// @return Content of a file or Qt resource, empty if it cannot be read
QByteArray readFile(const QString& path);

}  // namespace TestFixtures
