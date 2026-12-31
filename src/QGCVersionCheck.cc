#include "QGCVersionCheck.h"

#include <QtCore/QApplicationStatic>
#include <QtCore/QCoreApplication>
#include <QtCore/QFile>
#include <QtCore/QTextStream>
#include <QtCore/QVersionNumber>

#include "AppSettings.h"
#include "Fact.h"
#include "QGCApplication.h"
#include "QGCCorePlugin.h"
#include "QGCFileDownload.h"
#include "QGCLoggingCategory.h"
#include "ReleaseVersion.h"
#include "SettingsManager.h"

QGC_LOGGING_CATEGORY(QGCVersionCheckLog, "Utilities.QGCVersionCheck")

Q_APPLICATION_STATIC(QGCVersionCheck, _qgcVersionCheckInstance);

QGCVersionCheck::QGCVersionCheck(QObject* parent)
    : QObject(parent)
{}

QGCVersionCheck* QGCVersionCheck::instance()
{
    return _qgcVersionCheckInstance();
}

bool QGCVersionCheck::isNewerVersion(const QString& currentVersion, const QString& latestVersion)
{
    const QVersionNumber current = ReleaseVersion::fromTag(currentVersion);
    const QVersionNumber latest = ReleaseVersion::fromTag(latestVersion);
    return !current.isNull() && !latest.isNull() && latest > current;
}

bool QGCVersionCheck::shouldNotify(const QString& latestVersion, const QString& lastNotifiedVersion)
{
    return ReleaseVersion::isUnseen(ReleaseVersion::fromTag(latestVersion), ReleaseVersion::fromTag(lastNotifiedVersion));
}

void QGCVersionCheck::start()
{
    if (ReleaseVersion::fromTag(QCoreApplication::applicationVersion()).isNull()) {
        return;
    }

    const QString versionCheckFile = QGCCorePlugin::instance()->stableVersionCheckFileUrl();
    if (versionCheckFile.isEmpty()) {
        return;
    }

    QGCFileDownload* const download = new QGCFileDownload(this);
    (void) connect(download, &QGCFileDownload::finished, this, [this, download](bool success, const QString& localFile, const QString& errorMsg) {
        download->deleteLater();
        _downloadComplete(success, localFile, errorMsg);
    });
    if (!download->start(versionCheckFile)) {
        qCDebug(QGCVersionCheckLog) << "Download QGC stable version failed to start" << download->errorString();
        download->deleteLater();
    }
}

void QGCVersionCheck::_downloadComplete(bool success, const QString& localFile, const QString& errorMsg)
{
    if (!success) {
        if (!errorMsg.isEmpty()) {
            qCDebug(QGCVersionCheckLog) << "Download QGC stable version failed" << errorMsg;
        }
        return;
    }

    QFile versionFile(localFile);
    if (!versionFile.open(QIODevice::ReadOnly)) {
        return;
    }

    QTextStream textStream(&versionFile);
    const QString version = textStream.readLine();
    qCDebug(QGCVersionCheckLog) << version;

    if (!isNewerVersion(QCoreApplication::applicationVersion(), version)) {
        return;
    }

    _newStableVersion = version;
    emit newStableVersionChanged();

    Fact* const lastNotifiedFact = SettingsManager::instance()->appSettings()->lastNotifiedStableVersion();
    if (shouldNotify(version, lastNotifiedFact->rawValue().toString())) {
        lastNotifiedFact->setRawValue(version);
        const QString url = QGCCorePlugin::instance()->stableDownloadUrl();
        qgcApp()->showAppMessage(tr("There is a newer version of %1 available. You can download it from <a href=\"%2\">%2</a>.").arg(QCoreApplication::applicationName(), url),
                                 tr("New Version Available"));
    }
}
