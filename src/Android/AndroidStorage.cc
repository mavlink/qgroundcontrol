#include "AndroidStorage.h"

#include <utility>

#include <QtCore/QCoreApplication>
#include <QtCore/QJniEnvironment>
#include <QtCore/QJniObject>
#include <QtCore/QMetaObject>

#include "AndroidInterface.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(AndroidStorageLog, "Android.AndroidStorage")

namespace AndroidInterface {

/// Used on the main thread only.
static std::function<void(bool granted)> storagePermissionHandler;

void storagePermissionsResult(bool granted)
{
    QCoreApplication* const app = QCoreApplication::instance();
    if (!app) {
        return;
    }

    (void) QMetaObject::invokeMethod(
        app,
        [granted]() {
            if (storagePermissionHandler) {
                storagePermissionHandler(granted);
            }
        },
        Qt::QueuedConnection);
}

void setStoragePermissionHandler(std::function<void(bool granted)> handler)
{
    storagePermissionHandler = std::move(handler);
}

static QString activityStringMethod(const char* methodName)
{
    const QJniObject result = QJniObject::callStaticObjectMethod(kJniQGCActivityClassName, methodName, "()Ljava/lang/String;");
    QJniEnvironment env;
    if (env.checkAndClearExceptions()) {
        qCWarning(AndroidStorageLog) << "Exception in" << methodName;
        return QString();
    }
    if (!result.isValid()) {
        qCWarning(AndroidStorageLog) << "Call to java" << methodName << "failed: Invalid Result";
        return QString();
    }

    return result.toString();
}

bool checkStoragePermissions()
{
    const bool hasPermission = QJniObject::callStaticMethod<jboolean>(kJniQGCActivityClassName, "checkStoragePermissions", "()Z");
    QJniEnvironment env;
    if (env.checkAndClearExceptions()) {
        qCWarning(AndroidStorageLog) << "Exception in checkStoragePermissions";
        return false;
    }

    if (hasPermission) {
        qCDebug(AndroidStorageLog) << "Storage permissions granted";
    } else {
        qCWarning(AndroidStorageLog) << "Storage permissions not granted";
    }

    return hasPermission;
}

QString getSDCardPath()
{
    if (!checkStoragePermissions()) {
        qCWarning(AndroidStorageLog) << "Storage Permission Denied";
        return QString();
    }

    return activityStringMethod("getSDCardPath");
}

QString getDocumentsPath()
{
    return activityStringMethod("getDocumentsPath");
}

void scanMediaFile(const QString& file)
{
    const QJniObject path = QJniObject::fromString(file);
    QJniObject::callStaticMethod<void>(kJniQGCActivityClassName, "scanMediaFile", "(Ljava/lang/String;)V", path.object<jstring>());
    QJniEnvironment env;
    if (env.checkAndClearExceptions()) {
        qCWarning(AndroidStorageLog) << "Exception in scanMediaFile";
    }
}

}  // namespace AndroidInterface
