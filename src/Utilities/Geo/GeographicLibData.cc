#include "GeographicLibData.h"

#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryDir>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(GeographicLibDataLog, "Utilities.Geo.GeographicLibData")

std::unique_ptr<const QTemporaryDir> unpackGeographicLibData(const QStringList& resources)
{
    auto directory = std::make_unique<const QTemporaryDir>();
    for (const QString& resource : resources) {
        if (!directory->isValid() || !QFile::copy(resource, directory->filePath(QFileInfo(resource).fileName()))) {
            qCWarning(GeographicLibDataLog) << "Cannot unpack" << resource;
            return nullptr;
        }
    }
    return directory;
}
