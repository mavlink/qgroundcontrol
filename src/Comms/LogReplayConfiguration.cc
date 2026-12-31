#include "LogReplayConfiguration.h"

#include <QtCore/QFileInfo>

#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(LogReplayConfigurationLog, "Comms.LogReplayConfiguration")

LogReplayConfiguration::LogReplayConfiguration(const QString& name, QObject* parent)
    : LinkConfiguration(name, parent)
{
    qCDebug(LogReplayConfigurationLog) << this;
}

LogReplayConfiguration::LogReplayConfiguration(const LogReplayConfiguration* copy, QObject* parent)
    : LinkConfiguration(copy, parent)
    , _logFilename(copy->logFilename())
{
    qCDebug(LogReplayConfigurationLog) << this;
}

LogReplayConfiguration::~LogReplayConfiguration()
{
    qCDebug(LogReplayConfigurationLog) << this;
}

void LogReplayConfiguration::copyFrom(const LinkConfiguration* source)
{
    const auto* logReplaySource = qobject_cast<const LogReplayConfiguration*>(source);
    if (!logReplaySource) {
        qCWarning(LogReplayConfigurationLog) << "Invalid source configuration type";
        return;
    }

    LinkConfiguration::copyFrom(source);

    setLogFilename(logReplaySource->logFilename());
}

void LogReplayConfiguration::loadSettings(QSettings& settings, const QString& root)
{
    settings.beginGroup(root);

    setLogFilename(settings.value(QStringLiteral("logFilename")).toString());

    settings.endGroup();
}

void LogReplayConfiguration::saveSettings(QSettings& settings, const QString& root) const
{
    settings.beginGroup(root);

    settings.setValue(QStringLiteral("logFilename"), _logFilename);

    settings.endGroup();
}

QString LogReplayConfiguration::logFilenameShort() const
{
    return QFileInfo(_logFilename).fileName();
}

void LogReplayConfiguration::setLogFilename(const QString& logFilename)
{
    if (logFilename != _logFilename) {
        _logFilename = logFilename;
        emit filenameChanged();
    }
}
