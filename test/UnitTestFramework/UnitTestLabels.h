#pragma once

#include <QtCore/QHash>
#include <QtCore/QStringList>

namespace QGCUnitTest {

/// The labels of each suite that add_qgc_test() registers with CTest. CMake generates the table.
const QHash<QString, QStringList>& testLabels();

/// Every label in the table, sorted
QStringList availableLabels();

}  // namespace QGCUnitTest
