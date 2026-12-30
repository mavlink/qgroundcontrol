#pragma once

#include "LinkConfiguration.h"

class LogReplayConfiguration : public LinkConfiguration
{
    Q_OBJECT

    // clang-format off
    Q_PROPERTY(QString filename READ logFilename WRITE setLogFilename NOTIFY filenameChanged)
    // clang-format on

public:
    explicit LogReplayConfiguration(const QString& name, QObject* parent = nullptr);
    explicit LogReplayConfiguration(const LogReplayConfiguration* copy, QObject* parent = nullptr);
    ~LogReplayConfiguration() override;

    LinkType type() const override { return LinkConfiguration::TypeLogReplay; }
    void copyFrom(const LinkConfiguration* source) override;
    void loadSettings(QSettings& settings, const QString& root) override;
    void saveSettings(QSettings& settings, const QString& root) const override;
    QString settingsURL() const override { return QStringLiteral("LogReplaySettings.qml"); }
    QString settingsTitle() const override { return tr("Log Replay Link Settings"); }

    QString logFilenameShort() const;
    QString logFilename() const { return _logFilename; }
    void setLogFilename(const QString& logFilename);

signals:
    void filenameChanged();

private:
    QString _logFilename;
};
