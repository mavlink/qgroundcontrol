#pragma once

#include <QtCore/QList>
#include <QtCore/QObject>
#include <QtCore/QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

class QGCFileDialogController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

    /// An import is under way. There is one at a time.
    Q_PROPERTY(bool importing READ importing NOTIFY importingChanged)

public:
    explicit QGCFileDialogController(QObject* parent = nullptr);
    ~QGCFileDialogController();

    bool importing() const { return _importing; }

    /// Return all file in the specified path which match the specified extension
    Q_INVOKABLE static QStringList getFiles(const QString& directoryPath, const QStringList& nameFilters);

    /// Returns the fully qualified file name from the specified parts.
    /// If filename has no file extension the first file extension is nameFilters is added to the filename.
    Q_INVOKABLE static QString fullyQualifiedFilename(const QString& directoryPath, const QString& filename, const QStringList& nameFilters = QStringList());

    /// Check for file existence of specified fully qualified file name
    Q_INVOKABLE static bool fileExists(const QString& filename);

    /// Deletes the file specified by the fully qualified file name, and with a .shp file the ones it needs
    Q_INVOKABLE static void deleteFile(const QString& filename);

    Q_INVOKABLE static QString urlToLocalFile(QUrl url);

    /// Converts a local file path to a properly formed file:// url.
    Q_INVOKABLE static QUrl localFileToUrl(const QString& localFile);

    /// Important: Should only be used in mobile builds where default save location cannot be changed.
    /// Returns the standard QGC location portion of a fully qualified folder path.
    /// Example: "/Users/Don/Document/QGroundControl/Missions" returns "QGroundControl/Missions"
    Q_INVOKABLE static QString fullFolderPathToShortMobilePath(const QString& fullFolderPath);

    /// The files picked in a FileDialog, for use in its onAccepted. On Android its own selectedFile keeps the
    /// previous file, or none, when the new one is from another app than Android's own file providers.
    Q_INVOKABLE static QList<QUrl> pickedFiles(QObject* fileDialog);

    /// Copies a file to a folder, under a new name if its own is taken. fileImported or importFailed follows.
    /// @param urls The file, which can be a content:// url of Android. A .shp file needs its .shx and .prj files too.
    /// @param directoryPath Existing folder to copy to
    /// @param nameFilters Files to accept, such as "*.plan". Empty accepts any file.
    Q_INVOKABLE void importFiles(const QList<QUrl>& urls, const QString& directoryPath, const QStringList& nameFilters);

    /// @name Unit test file dialog shim
    /// Native file dialogs cannot be driven from automated tests. Tests arm the
    /// shim with the result the next dialog should produce; QGCFileDialog.qml
    /// checks testHookArmed() in openForLoad()/openForSave() and, when armed,
    /// emits acceptedForLoad/acceptedForSave (or rejected) directly instead of
    /// opening the native dialog. Outside of unit test builds the hook is never
    /// armed and the QML check is a no-op.
    ///@{

    /// Returns true if a test result has been armed for the next dialog open.
    Q_INVOKABLE static bool testHookArmed();

    /// Returns the armed file path (empty for reject) and disarms the hook.
    Q_INVOKABLE static QString takeTestNextFile();

#ifdef QGC_UNITTEST_BUILD
    /// Arms the next dialog open to be accepted with the specified file.
    static void setTestNextFileForAccept(const QString& file);

    /// Arms the next dialog open to be rejected.
    static void setTestRejectNext();
#endif
    ///@}

signals:
    void importingChanged();

    /// Emitted when the selected file has been copied.
    /// @param filePath Fully-qualified path of the copy
    void fileImported(const QString& filePath);

    /// Emitted when the import operation fails.
    /// @param errorMessage Human-readable description of the error.
    void importFailed(const QString& errorMessage);

private:
    void _setImporting(bool importing);

    bool _importing = false;
};
