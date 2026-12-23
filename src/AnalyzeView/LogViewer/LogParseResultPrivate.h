#pragma once

// Private implementation detail shared between LogFileParser.cc and ULogFullHandler.cc.
// Do NOT include this header from any public-facing header.

#include <functional>

#include <QtCore/QDateTime>
#include <QtCore/QHash>
#include <QtCore/QPointF>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QVariantList>
#include <QtCore/QVector>

/// Callback invoked periodically during async parsing to report byte-position progress.
/// @param progress 0.0–1.0 fraction of the file consumed so far.
using ProgressCallback = std::function<void(float)>;

/// Asked regularly during parsing. Once it returns true, the parser returns early with a result that is not ok.
using CancelCheck = std::function<bool()>;

struct LogParseResult
{
    enum class SourceType
    {
        Unknown,
        PX4ULog,
        APMDataFlash
    };

    bool ok = false;
    QString errorMessage;
    QStringList availableFields;
    QStringList plottableFields;
    QVariantList parameters;
    QVariantList events;
    QVariantList messages;
    QVariantList modeSegments;
    QVariantList dropouts;
    QHash<QString, QVector<QPointF>> fieldSamples;
    double minTimestamp = -1.0;
    double maxTimestamp = -1.0;
    int sampleCount = 0;
    QString detectedVehicleType;
    SourceType sourceType = SourceType::Unknown;
    int firmwareMajorVersion = -1;
    int firmwareMinorVersion = -1;
    QDateTime startTime;
};
