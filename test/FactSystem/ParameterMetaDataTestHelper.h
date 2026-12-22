#pragma once

#include <QtCore/QDir>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QTemporaryFile>

#include "ParameterMetaData.h"

/// Instantiate a ParameterMetaData subclass, load JSON data, and return it.
template <typename T>
T* loadMetaDataFromJson(const QByteArray& jsonData, QObject* parent)
{
    QTemporaryFile tmpFile(QDir::temp().filePath(QStringLiteral("XXXXXX.json")));
    if (!tmpFile.open() || (tmpFile.write(jsonData) != jsonData.size())) {
        return nullptr;
    }
    tmpFile.close();

    auto* meta = new T(parent);
    meta->loadParameterFactMetaDataFile(tmpFile.fileName());
    return meta;
}
