#include "QGCFileDialogController.h"

#include <algorithm>
#include <memory>
#include <vector>

#include <QtConcurrent/QtConcurrentRun>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QTemporaryFile>
#include <QtGui/qpa/qplatformdialoghelper.h>
#include <QtQuickDialogs2/private/qquickabstractdialog_p.h>

#include "AppSettings.h"
#include "QGCFileHelper.h"
#include "QGCLoggingCategory.h"
#include "SettingsManager.h"

QGC_LOGGING_CATEGORY(QGCFileDialogControllerLog, "QMLControls.QGCFileDialogController")

/// Files that a .shp file can't be read without
static const QStringList kShapefileCompanions{QStringLiteral("shx"), QStringLiteral("prj")};

static bool isShapefile(const QString& fileName)
{
    return QFileInfo(fileName).suffix().compare(QStringLiteral("shp"), Qt::CaseInsensitive) == 0;
}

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
    if (isShapefile(filename)) {
        for (const QString& suffix : kShapefileCompanions) {
            QFile::remove(filename.chopped(QFileInfo(filename).suffix().size()) + suffix);
        }
    }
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

QList<QUrl> QGCFileDialogController::pickedFiles(QObject* fileDialog)
{
    const auto* const dialog = qobject_cast<QQuickAbstractDialog*>(fileDialog);
    const auto* const helper = dialog ? qobject_cast<QPlatformFileDialogHelper*>(dialog->handle()) : nullptr;
    return helper ? helper->selectedFiles() : QList<QUrl>();
}

/// Returns null when it failed
static std::unique_ptr<QTemporaryFile> copyToTemporaryFile(const QString& sourcePath, const QDir& directory)
{
    QFile source(sourcePath);
    if (!source.open(QIODevice::ReadOnly)) {
        qCWarning(QGCFileDialogControllerLog) << "Could not open the file to import:" << source.errorString();
        return nullptr;
    }

    // Not QFile::copy, which fails for a content provider that does not tell the size of the file
    auto copy = std::make_unique<QTemporaryFile>(directory.filePath(QStringLiteral(".import.XXXXXX")));
    bool copied = copy->open();
    while (copied) {
        const QByteArray data = source.read(QGCFileHelper::kBufferSizeMax);
        if (data.isEmpty()) {
            copied = (source.error() == QFileDevice::NoError);
            break;
        }
        copied = (copy->write(data) == data.size());
    }
    if (!copied || !copy->flush()) {
        qCWarning(QGCFileDialogControllerLog) << "Could not copy the file to import to" << directory.path() << source.errorString() << copy->errorString();
        return nullptr;
    }
    // Temporary files are for their owner alone
    (void) copy->setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ReadGroup | QFile::ReadOther);
    return copy;
}

/// Copies files that belong together, under one base name that none of them replaces a file with.
/// @param suffixes With the dot, one for each source
/// @return Path of the first file's copy, empty when it failed
static QString copyToFolder(const QStringList& sourcePaths, const QString& baseName, const QStringList& suffixes, const QString& directoryPath)
{
    const QDir directory(directoryPath);
    constexpr int kMaxAttempts = 5;
    for (int attempt = 0; attempt < kMaxAttempts; attempt++) {
        std::vector<std::unique_ptr<QTemporaryFile>> copies;
        for (const QString& sourcePath : sourcePaths) {
            copies.push_back(copyToTemporaryFile(sourcePath, directory));
            if (!copies.back()) {
                return QString();
            }
        }

        // Only now, since copying can take long enough for another file to take the name
        QStringList filePaths;
        const auto anyExists = [&filePaths] { return std::ranges::any_of(filePaths, [](const QString& filePath) { return QFileInfo::exists(filePath); }); };
        for (int i = 0; filePaths.isEmpty() || anyExists(); i++) {
            filePaths.clear();
            for (const QString& suffix : suffixes) {
                filePaths.append(directory.filePath(((i == 0) ? baseName : QStringLiteral("%1_%2").arg(baseName, QString::number(i))) + suffix));
            }
        }

        // The first file last, so that it never shows up without the others. Renaming does not replace a file.
        qsizetype remaining = filePaths.size();
        while ((remaining > 0) && copies[static_cast<size_t>(remaining - 1)]->rename(filePaths[remaining - 1])) {
            remaining--;
        }
        if (remaining == 0) {
            for (const std::unique_ptr<QTemporaryFile>& copy : copies) {
                copy->setAutoRemove(false);
            }
            return filePaths.first();
        }
        if (!QFileInfo::exists(filePaths[remaining - 1])) {
            qCWarning(QGCFileDialogControllerLog) << "Could not rename the imported file to" << filePaths[remaining - 1]
                                                  << copies[static_cast<size_t>(remaining - 1)]->errorString();
            return QString();
        }
        // The name was taken in the meantime. A failed rename can lose the copy, so make a new one.
    }
    qCWarning(QGCFileDialogControllerLog) << "Found no free name for the imported file" << baseName;
    return QString();
}

void QGCFileDialogController::_setImporting(bool importing)
{
    if (importing != _importing) {
        _importing = importing;
        emit importingChanged();
    }
}

void QGCFileDialogController::importFiles(const QList<QUrl>& urls, const QString& directoryPath, const QStringList& nameFilters)
{
    if (_importing) {
        return;
    }
    if (directoryPath.isEmpty() || !QDir(directoryPath).exists()) {
        qCWarning(QGCFileDialogControllerLog) << "Import folder does not exist:" << directoryPath;
        emit importFailed(tr("The folder to import to does not exist"));
        return;
    }
    if (urls.isEmpty()) {
        qCWarning(QGCFileDialogControllerLog) << "The file dialog returned no file";
        emit importFailed(tr("Failed to import file"));
        return;
    }

    struct PickedFile
    {
        QString path;
        QFileInfo name;
    };

    QList<PickedFile> files;
    QList<PickedFile> acceptedFiles;
    for (const QUrl& url : urls) {
        // Not from the url: that of an Android content provider need not hold the name
        const QString path = urlToLocalFile(url);
        const QString fileName = QGCFileHelper::safeFileName(QFileInfo(path).fileName());
        qCDebug(QGCFileDialogControllerLog) << "Picked" << fileName << url;
        files.append({path, QFileInfo(fileName)});
        if (nameFilters.isEmpty() || QDir::match(nameFilters, fileName)) {
            acceptedFiles.append(files.last());
        }
    }
    if (acceptedFiles.isEmpty()) {
        emit importFailed(tr("Only files of these types can be imported here: %1").arg(nameFilters.join(QStringLiteral(", "))));
        return;
    }
    if (acceptedFiles.size() > 1) {
        emit importFailed(tr("Only one file can be imported at a time"));
        return;
    }

    const PickedFile& file = acceptedFiles.first();
    const QString baseName = file.name.completeBaseName();
    QStringList sourcePaths{file.path};
    QStringList suffixes{file.name.suffix().isEmpty() ? QString() : (QLatin1Char('.') + file.name.suffix())};
    if (isShapefile(file.name.fileName())) {
        suffixes = {QStringLiteral(".shp")};
        for (const QString& suffix : kShapefileCompanions) {
            const auto companion = std::ranges::find_if(
                files, [&](const PickedFile& candidate) { return candidate.name.fileName().compare(baseName + QLatin1Char('.') + suffix, Qt::CaseInsensitive) == 0; });
            if (companion == files.cend()) {
                emit importFailed(tr("Select the .shp, .shx and .prj files of the shapefile together"));
                return;
            }
            sourcePaths.append(companion->path);
            suffixes.append(QLatin1Char('.') + suffix);
        }
    }

    _setImporting(true);
    // A large file, or one that a cloud provider still has to download, takes a while
    QtConcurrent::run(copyToFolder, sourcePaths, baseName, suffixes, directoryPath).then(this, [this](const QString& filePath) {
        _setImporting(false);
        if (filePath.isEmpty()) {
            emit importFailed(tr("Failed to import file"));
        } else {
            qCDebug(QGCFileDialogControllerLog) << "File imported to:" << filePath;
            emit fileImported(filePath);
        }
    });
}
