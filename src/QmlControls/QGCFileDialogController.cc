#include "QGCFileDialogController.h"

#include <QtConcurrent/QtConcurrentRun>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QSaveFile>

#include "AppSettings.h"
#include "QGCFileHelper.h"
#include "QGCLoggingCategory.h"
#include "SettingsManager.h"

QGC_LOGGING_CATEGORY(QGCFileDialogControllerLog, "QMLControls.QGCFileDialogController")

#ifdef QGC_UNITTEST_BUILD
static bool s_testHookArmed = false;
static QString s_testNextFile;

bool QGCFileDialogController::testHookArmed()
{
    return s_testHookArmed;
}

QString QGCFileDialogController::takeTestNextFile()
{
    s_testHookArmed = false;
    const QString file = s_testNextFile;
    s_testNextFile.clear();
    return file;
}

void QGCFileDialogController::setTestNextFileForAccept(const QString& file)
{
    s_testHookArmed = true;
    s_testNextFile = file;
}

void QGCFileDialogController::setTestRejectNext()
{
    s_testHookArmed = true;
    s_testNextFile.clear();
}
#else
bool QGCFileDialogController::testHookArmed()
{
    return false;
}

QString QGCFileDialogController::takeTestNextFile()
{
    return QString();
}
#endif

QGCFileDialogController::QGCFileDialogController(QObject* parent)
    : QObject(parent)
{
    qCDebug(QGCFileDialogControllerLog) << this;
}

QGCFileDialogController::~QGCFileDialogController()
{
    qCDebug(QGCFileDialogControllerLog) << this;
}

QStringList QGCFileDialogController::getFiles(const QString& directoryPath, const QStringList& nameFilters)
{
    qCDebug(QGCFileDialogControllerLog) << "getFiles" << directoryPath << nameFilters;

    QDir fileDir(directoryPath);
    const QFileInfoList fileInfoList = fileDir.entryInfoList(nameFilters, QDir::Files, QDir::Name);

    QStringList files;
    for (const QFileInfo& fileInfo : fileInfoList) {
        qCDebug(QGCFileDialogControllerLog) << "getFiles found" << fileInfo.fileName();
        files << fileInfo.fileName();
    }

    return files;
}

bool QGCFileDialogController::fileExists(const QString& filename)
{
    return QFile(filename).exists();
}

QString QGCFileDialogController::fullyQualifiedFilename(const QString& directoryPath, const QString& filename, const QStringList& nameFilters)
{
    QString firstFileExtention;

    // Check that the filename has one of the specified file extensions

    bool extensionFound = true;
    if (nameFilters.count()) {
        extensionFound = false;
        for (const QString& nameFilter : nameFilters) {
            if (nameFilter.startsWith("*.")) {
                const QString fileExtension = nameFilter.right(nameFilter.length() - 2);
                if (fileExtension != "*") {
                    if (firstFileExtention.isEmpty()) {
                        firstFileExtention = fileExtension;
                    }
                    if (filename.endsWith(fileExtension)) {
                        extensionFound = true;
                        break;
                    }
                }
            } else if (nameFilter != "*") {
                qCWarning(QGCFileDialogControllerLog) << "unsupported name filter format" << nameFilter;
            }
        }
    }

    // Add the extension if it is missing
    QString filenameWithExtension = filename;
    if (!extensionFound) {
        filenameWithExtension = QStringLiteral("%1.%2").arg(filename).arg(firstFileExtention);
    }

    return (directoryPath + QStringLiteral("/") + filenameWithExtension);
}

void QGCFileDialogController::deleteFile(const QString& filename)
{
    QFile::remove(filename);
}

QString QGCFileDialogController::fullFolderPathToShortMobilePath(const QString& fullFolderPath)
{
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    const QString defaultSavePath = SettingsManager::instance()->appSettings()->savePath()->rawValueString();
    if (fullFolderPath.startsWith(defaultSavePath)) {
        return QCoreApplication::applicationName() + fullFolderPath.mid(fullFolderPath.lastIndexOf(QLatin1Char('/')));
    }
#else
    qCWarning(QGCFileDialogControllerLog) << Q_FUNC_INFO << "should only be used in mobile builds";
#endif
    return fullFolderPath;
}

QString QGCFileDialogController::urlToLocalFile(QUrl url)
{
    // For some strange reason on Qt6 running on Linux files returned by FileDialog are not returned as local file urls.
    // Seems to be new behavior with Qt6.
    QString result;
    if (url.isLocalFile()) {
        result = url.toLocalFile();
    } else {
        result = url.toString();
    }

#ifndef Q_OS_WIN
    // Qt6 Linux FileDialog can return file URLs missing the third slash
    // (file://path instead of file:///path). Qt parses that as host=first-segment,
    // path=rest, and toLocalFile() yields "//host/rest" (UNC-style). On non-Windows
    // platforms drop the spurious leading slash so it becomes a normal absolute path.
    if (result.startsWith(QStringLiteral("//"))) {
        result = result.mid(1);
    }
#endif

    return result;
}

QUrl QGCFileDialogController::localFileToUrl(const QString& localFile)
{
    // Empty in, empty out - QUrl::fromLocalFile("") would return the degenerate "file:" url
    return localFile.isEmpty() ? QUrl() : QUrl::fromLocalFile(localFile);
}

/// Returns the path of the copy, empty when it failed
static QString copyToFolder(const QString& sourcePath, const QString& fileName, const QString& directoryPath)
{
    QFile source(sourcePath);
    if (fileName.isEmpty() || !source.open(QIODevice::ReadOnly)) {
        qCWarning(QGCFileDialogControllerLog) << "Could not open the file to import:" << source.errorString();
        return QString();
    }

    const QDir directory(directoryPath);
    const QFileInfo nameInfo(fileName);
    const QString suffix = nameInfo.suffix().isEmpty() ? QString() : (QLatin1Char('.') + nameInfo.suffix());
    QString filePath = directory.filePath(fileName);
    for (int i = 1; QFileInfo::exists(filePath); i++) {
        filePath = directory.filePath(QStringLiteral("%1_%2%3").arg(nameInfo.completeBaseName(), QString::number(i), suffix));
    }

    // Not QFile::copy, which fails for a content provider that does not tell the size of the file
    QSaveFile copy(filePath);
    bool copied = copy.open(QIODevice::WriteOnly);
    while (copied) {
        const QByteArray data = source.read(QGCFileHelper::kBufferSizeMax);
        if (data.isEmpty()) {
            copied = (source.error() == QFileDevice::NoError);
            break;
        }
        copied = (copy.write(data) == data.size());
    }
    if (!copied || !copy.commit()) {
        qCWarning(QGCFileDialogControllerLog) << "Could not copy the file to import to" << filePath << source.errorString() << copy.errorString();
        return QString();
    }
    return filePath;
}

void QGCFileDialogController::_setImporting(bool importing)
{
    if (importing != _importing) {
        _importing = importing;
        emit importingChanged();
    }
}

void QGCFileDialogController::importFile(const QUrl& url, const QString& directoryPath, const QStringList& nameFilters)
{
    if (_importing) {
        return;
    }
    if (directoryPath.isEmpty() || !QDir(directoryPath).exists()) {
        qCWarning(QGCFileDialogControllerLog) << "Import folder does not exist:" << directoryPath;
        emit importFailed(tr("The folder to import to does not exist"));
        return;
    }

    // Not from the url: that of an Android content provider need not hold the name
    const QString sourcePath = urlToLocalFile(url);
    const QString fileName = QGCFileHelper::safeFileName(QFileInfo(sourcePath).fileName());
    if (!nameFilters.isEmpty() && !QDir::match(nameFilters, fileName)) {
        emit importFailed(tr("Only files of these types can be imported here: %1").arg(nameFilters.join(QStringLiteral(", "))));
        return;
    }

    _setImporting(true);
    // A large file, or one that a cloud provider still has to download, takes a while
    QtConcurrent::run(copyToFolder, sourcePath, fileName, directoryPath).then(this, [this](const QString& filePath) {
        _setImporting(false);
        if (filePath.isEmpty()) {
            emit importFailed(tr("Failed to import file"));
        } else {
            qCDebug(QGCFileDialogControllerLog) << "File imported to:" << filePath;
            emit fileImported(filePath);
        }
    });
}
