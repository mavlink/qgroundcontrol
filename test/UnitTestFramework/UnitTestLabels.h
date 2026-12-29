#pragma once

#include <QtCore/QHash>
#include <QtCore/QSet>
#include <QtCore/QStringList>

namespace QGCUnitTest {

/// The labels of each suite that add_qgc_test() registers with CTest. CMake generates the table.
const QHash<QString, QStringList>& testLabels();

/// The suites that add_qgc_test() registers as LIGHTWEIGHT: they need only QCoreApplication
const QSet<QString>& lightweightTests();

/// Every label in the table, sorted
QStringList availableLabels();

}  // namespace QGCUnitTest
