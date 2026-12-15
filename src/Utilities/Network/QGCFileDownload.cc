#include "QGCFileDownload.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QSaveFile>
#include <QtCore/QStandardPaths>
#include <QtNetwork/QNetworkAccessManager>

#include "QGCCompression.h"
#include "QGCCompressionJob.h"
#include "QGCFileHelper.h"
#include "QGCLoggingCategory.h"

QGC_LOGGING_CATEGORY(QGCFileDownloadLog, "Utilities.QGCFileDownload")

QGCFileDownload::QGCFileDownload(QObject* parent)
    : QObject(parent)
    , _networkManager(QGCNetworkHelper::createNetworkManager(this))
{
    qCDebug(QGCFileDownloadLog) << "Created" << this;
}

QGCFileDownload::~QGCFileDownload()
{
    qCDebug(QGCFileDownloadLog) << "Destroying" << this;
    cancel();
}

// ============================================================================
// Property Setters
// ============================================================================

void QGCFileDownload::setAutoDecompress(bool enabled)
{
    if (_autoDecompress != enabled) {
        _autoDecompress = enabled;
        emit autoDecompressChanged(enabled);
    }
}

void QGCFileDownload::setOutputPath(const QString& path)
{
    if (_outputPath != path) {
        _outputPath = path;
        emit outputPathChanged(path);
    }
}

void QGCFileDownload::setExpectedHash(const QString& hash)
{
    if (_expectedHash != hash) {
        _expectedHash = hash;
        emit expectedHashChanged(hash);
    }
}

void QGCFileDownload::setCache(QAbstractNetworkCache* cache)
{
    _networkManager->setCache(cache);
}

void QGCFileDownload::setTimeout(int timeoutMs)
{
    _timeoutMs = timeoutMs;
}

// ============================================================================
// Public Slots
// ============================================================================

bool QGCFileDownload::start(const QString& remoteUrl)
{
    QGCNetworkHelper::RequestConfig config;
    config.timeoutMs = _timeoutMs;
    config.allowRedirects = true;
    return start(remoteUrl, config);
}

bool QGCFileDownload::start(const QString& remoteUrl, const QGCNetworkHelper::RequestConfig& config)
{
    if (isRunning()) {
        qCWarning(QGCFileDownloadLog) << "Download already in progress";
        return false;
    }

    if (remoteUrl.isEmpty()) {
        qCWarning(QGCFileDownloadLog) << "Empty URL provided";
        _setErrorString(tr("Empty URL"));
        return false;
    }

    // Parse URL
    QUrl url;
    if (remoteUrl.startsWith(QLatin1String("http:"), Qt::CaseInsensitive) || remoteUrl.startsWith(QLatin1String("https:"), Qt::CaseInsensitive)) {
        // Never a local path, also when it is not a URL that can be fetched: it is refused as invalid below
        if (QGCNetworkHelper::isValidHttpUrl(remoteUrl)) {
            url.setUrl(remoteUrl);
        }
    } else if (QGCFileHelper::isLocalPath(remoteUrl)) {
        url = QUrl::fromLocalFile(QGCFileHelper::toLocalPath(remoteUrl));
    } else {
        // Assume it's a local file path
        url = QUrl::fromLocalFile(remoteUrl);
    }

    if (!url.isValid()) {
        const QString redactedUrl = QGCNetworkHelper::redactedUrlForLogging(remoteUrl);
        qCWarning(QGCFileDownloadLog) << "Invalid URL:" << redactedUrl;
        _setErrorString(tr("Invalid URL: %1").arg(redactedUrl));
        return false;
    }

    // Reset state
    _cleanup();
    _url = url;
    emit urlChanged(_url);
    _bytesReceived = 0;
    emit bytesReceivedChanged(0);
    _totalBytes = -1;
    emit totalBytesChanged(-1);
    _setProgress(0.0);
    _setErrorString(QString());
    _finishEmitted = false;
    _lastResultFromCache = false;

    // Determine output path
    _localPath = _generateOutputPath(remoteUrl);
    if (_localPath.isEmpty()) {
        _setErrorString(tr("Unable to determine output path"));
        return false;
    }
    emit localPathChanged(_localPath);

    // Ensure parent directory exists
    if (!QGCFileHelper::ensureParentExists(_localPath)) {
        _setErrorString(tr("Cannot create output directory"));
        return false;
    }

    // The download is staged next to its destination and replaces it only on commit(), once the download is known
    // to be good: a failed one leaves whatever was there untouched
    _outputFile = new QSaveFile(_localPath, this);
    if (!_outputFile->open(QIODevice::WriteOnly)) {
        _setErrorString(tr("Cannot open output file: %1").arg(_outputFile->errorString()));
        delete _outputFile;
        _outputFile = nullptr;
        return false;
    }
    // Hashed as it is received: the staged file cannot be read back before it is committed
    _receivedHash = std::make_unique<QCryptographicHash>(QGCFileHelper::kDefaultHashAlgorithm);

    // Create request with configuration
    QNetworkRequest request = QGCNetworkHelper::createRequest(url, config);

    qCDebug(QGCFileDownloadLog) << "Starting download:" << url.toDisplayString(QUrl::RemoveUserInfo | QUrl::RemoveQuery | QUrl::RemoveFragment) << "to" << _localPath;

    // Start download
    _currentReply = _networkManager->get(request);
    if (_currentReply == nullptr) {
        qCWarning(QGCFileDownloadLog) << "QNetworkAccessManager::get failed";
        _setErrorString(tr("Failed to start download"));
        _cleanup();
        return false;
    }

    QGCNetworkHelper::ignoreSslErrorsIfNeeded(_currentReply);

    // Connect signals for streaming download
    connect(_currentReply, &QNetworkReply::downloadProgress, this, &QGCFileDownload::_onDownloadProgress);
    connect(_currentReply, &QNetworkReply::readyRead, this, &QGCFileDownload::_onReadyRead);
    connect(_currentReply, &QNetworkReply::finished, this, &QGCFileDownload::_onDownloadFinished);
    connect(_currentReply, &QNetworkReply::errorOccurred, this, &QGCFileDownload::_onDownloadError);

    _setState(State::Downloading);
    return true;
}

void QGCFileDownload::cancel()
{
    const bool shouldEmitCancel = (_state != State::Idle && _state != State::Completed && _state != State::Failed && _state != State::Cancelled);

    if (shouldEmitCancel) {
        _setState(State::Cancelled);
        _setErrorString(tr("Download cancelled"));
        _emitFinished(false, QString(), _errorString);
    }

    if (_currentReply != nullptr) {
        qCDebug(QGCFileDownloadLog) << "Cancelling download";
        _currentReply->abort();
    }

    if (_decompressionJob != nullptr && _decompressionJob->isRunning()) {
        _decompressionJob->cancel();
    }

    _cleanup();
}

// ============================================================================
// Private Slots
// ============================================================================

void QGCFileDownload::_onDownloadProgress(qint64 bytesReceived, qint64 totalBytes)
{
    _bytesReceived = bytesReceived;
    emit bytesReceivedChanged(bytesReceived);

    if (totalBytes != _totalBytes) {
        _totalBytes = totalBytes;
        emit totalBytesChanged(totalBytes);
    }

    if (totalBytes > 0) {
        _setProgress(static_cast<qreal>(bytesReceived) / static_cast<qreal>(totalBytes));
    }

    emit downloadProgress(bytesReceived, totalBytes);
}

void QGCFileDownload::_onReadyRead()
{
    if (_currentReply == nullptr || _outputFile == nullptr) {
        return;
    }

    // Stream data directly to file (memory-efficient)
    const QByteArray data = _currentReply->readAll();
    if (!_writeReplyData(data)) {
        _failForWriteError(QStringLiteral("readyRead"));
    }
}

void QGCFileDownload::_onDownloadFinished()
{
    QNetworkReply* reply = _currentReply;
    _currentReply = nullptr;

    if (reply == nullptr) {
        return;
    }
    reply->deleteLater();

    if (_state == State::Cancelled) {
        _cleanup();
        return;
    }

    _lastResultFromCache = reply->attribute(QNetworkRequest::SourceIsFromCacheAttribute).toBool();

    if (_outputFile != nullptr) {
        // Write any remaining data
        const QByteArray remaining = reply->readAll();
        if (!_writeReplyData(remaining)) {
            _failForWriteError(QStringLiteral("finished"));
            return;
        }
    }

    // Check for errors
    if (reply->error() != QNetworkReply::NoError) {
        _cleanup();
        // Error already handled in _onDownloadError
        if (_state == State::Downloading || _state == State::Verifying) {
            _setState(State::Failed);
            _emitFinished(false, QString(), QGCNetworkHelper::errorMessage(reply));
        }
        return;
    }

    // Check HTTP status for non-local files
    if (!reply->url().isLocalFile()) {
        const int statusCode = QGCNetworkHelper::httpStatusCode(reply);
        if (!QGCNetworkHelper::isHttpSuccess(statusCode)) {
            const QString error = tr("HTTP error %1: %2").arg(statusCode).arg(QGCNetworkHelper::httpStatusText(statusCode));
            _cleanup();
            _setErrorString(error);
            _setState(State::Failed);
            _emitFinished(false, QString(), error);
            return;
        }
    }

    // Verify hash if expected
    if (!_expectedHash.isEmpty()) {
        _setState(State::Verifying);
        if (!_verifyHash()) {
            _cleanup();
            _setState(State::Failed);
            _emitFinished(false, QString(), _errorString);
            return;
        }
    }

    if (_outputFile != nullptr) {
        if (!_outputFile->commit()) {
            _failForWriteError(QStringLiteral("commit"));
            return;
        }
        _cleanup();
    }

    qCDebug(QGCFileDownloadLog) << "Download finished:" << _localPath << "size:" << QFileInfo(_localPath).size();

    // Auto-decompress if enabled and file is compressed
    if (_autoDecompress && QGCCompression::isCompressedFile(_localPath)) {
        _startDecompression();
        return;
    }

    // Success!
    _setState(State::Completed);
    _emitFinished(true, _localPath, QString());
}

void QGCFileDownload::_onDownloadError(QNetworkReply::NetworkError code)
{
    if (_state == State::Cancelled) {
        return;
    }

    QString errorMsg;

    switch (code) {
    case QNetworkReply::OperationCanceledError:
        errorMsg = tr("Download cancelled");
        break;
    case QNetworkReply::ContentNotFoundError:
        errorMsg = tr("File not found (404)");
        break;
    case QNetworkReply::TimeoutError:
        errorMsg = tr("Connection timed out");
        break;
    case QNetworkReply::HostNotFoundError:
        errorMsg = tr("Host not found");
        break;
    case QNetworkReply::ConnectionRefusedError:
        errorMsg = tr("Connection refused");
        break;
    case QNetworkReply::SslHandshakeFailedError:
        errorMsg = tr("SSL handshake failed");
        break;
    default:
        if (_currentReply != nullptr) {
            errorMsg = QGCNetworkHelper::errorMessage(_currentReply);
        } else {
            errorMsg = tr("Network error: %1").arg(code);
        }
        break;
    }

    qCWarning(QGCFileDownloadLog) << "Download error:" << errorMsg << "url:" << _url.toDisplayString(QUrl::RemoveUserInfo | QUrl::RemoveQuery | QUrl::RemoveFragment);
    _setErrorString(errorMsg);
}

void QGCFileDownload::_onDecompressionFinished(bool success)
{
    if (_state == State::Cancelled) {
        _compressedFilePath.clear();
        return;
    }

    if (success) {
        const QString decompressedPath = _decompressionJob->outputPath();
        qCDebug(QGCFileDownloadLog) << "Decompression completed:" << decompressedPath;

        // Remove compressed file if different from output
        if (_compressedFilePath != decompressedPath && QFile::exists(_compressedFilePath)) {
            QFile::remove(_compressedFilePath);
        }

        _localPath = decompressedPath;
        emit localPathChanged(_localPath);

        _setState(State::Completed);
        _emitFinished(true, _localPath, QString());
    } else {
        const QString error = tr("Decompression failed: %1").arg(_decompressionJob->errorString());
        qCWarning(QGCFileDownloadLog) << error;
        _setErrorString(error);
        _setState(State::Failed);

        // Return compressed file path on decompression failure
        _emitFinished(false, _compressedFilePath, error);
    }

    _compressedFilePath.clear();
}

// ============================================================================
// Private Methods
// ============================================================================

void QGCFileDownload::_setState(State newState)
{
    if (_state != newState) {
        const bool wasRunning = isRunning();
        _state = newState;
        emit stateChanged(newState);

        if (wasRunning != isRunning()) {
            emit runningChanged(isRunning());
        }
    }
}

void QGCFileDownload::_setProgress(qreal progress)
{
    if (!qFuzzyCompare(_progress, progress)) {
        _progress = progress;
        emit progressChanged(progress);
    }
}

void QGCFileDownload::_setErrorString(const QString& error)
{
    if (_errorString != error) {
        _errorString = error;
        emit errorStringChanged(error);
    }
}

void QGCFileDownload::_cleanup()
{
    if (_currentReply != nullptr) {
        _currentReply->disconnect(this);
        _currentReply->deleteLater();
        _currentReply = nullptr;
    }

    // Deleting a file that was not committed discards what was staged
    delete _outputFile;
    _outputFile = nullptr;
    _receivedHash.reset();
}

void QGCFileDownload::_emitFinished(bool success, const QString& localPath, const QString& errorMessage)
{
    if (_finishEmitted) {
        return;
    }
    _finishEmitted = true;
    emit finished(success, localPath, errorMessage);
}

bool QGCFileDownload::_writeReplyData(const QByteArray& data)
{
    if (data.isEmpty()) {
        return true;
    }

    if (_outputFile == nullptr) {
        return false;
    }

    if (_outputFile->write(data) != data.size()) {
        return false;
    }
    if (_receivedHash) {
        _receivedHash->addData(data);
    }
    return true;
}

bool QGCFileDownload::_failForWriteError(const QString& context)
{
    const QString error = tr("Failed to write downloaded file (%1): %2").arg(context, _outputFile != nullptr ? _outputFile->errorString() : QString());
    qCWarning(QGCFileDownloadLog) << error;
    _setErrorString(error);
    _setState(State::Failed);

    if (_currentReply != nullptr) {
        _currentReply->disconnect(this);
        _currentReply->abort();
    }

    _cleanup();
    _emitFinished(false, QString(), error);
    return false;
}

QString QGCFileDownload::_generateOutputPath(const QString& remoteUrl) const
{
    // Use custom output path if set
    if (!_outputPath.isEmpty()) {
        return _outputPath;
    }

    // Find writable directory
    QString downloadDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    if (downloadDir.isEmpty()) {
        downloadDir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    }

    if (downloadDir.isEmpty()) {
        qCWarning(QGCFileDownloadLog) << "No writable download location found";
        return QString();
    }

    return QGCFileHelper::joinPath(downloadDir, outputFileName(remoteUrl));
}

QString QGCFileDownload::outputFileName(const QString& remoteUrl)
{
    QString fileName = QUrl(remoteUrl).fileName();

    // Strip query parameters
    const qsizetype queryIndex = fileName.indexOf(QLatin1Char('?'));
    if (queryIndex != -1) {
        fileName = fileName.left(queryIndex);
    }

    // QUrl::fileName() returns the last path segment percent-decoded, so an encoded separator (%5C, a directory
    // separator on Windows) is a literal one by now
    fileName = QGCFileHelper::safeFileName(fileName);

    return fileName.isEmpty() ? QStringLiteral("DownloadedFile") : fileName;
}

bool QGCFileDownload::_verifyHash()
{
    qCDebug(QGCFileDownloadLog) << "Verifying hash for:" << _localPath;

    if (!_receivedHash) {
        _setErrorString(tr("Failed to compute file hash"));
        return false;
    }
    const QString actualHash = QString::fromLatin1(_receivedHash->result().toHex());

    if (actualHash.compare(_expectedHash, Qt::CaseInsensitive) != 0) {
        _setErrorString(tr("Hash verification failed. Expected: %1, Got: %2").arg(_expectedHash, actualHash));
        return false;
    }

    qCDebug(QGCFileDownloadLog) << "Hash verified successfully";
    return true;
}

void QGCFileDownload::_startDecompression()
{
    _compressedFilePath = _localPath;
    const QString decompressedPath = QGCCompression::strippedPath(_localPath);

    qCDebug(QGCFileDownloadLog) << "Starting decompression:" << _localPath << "->" << decompressedPath;

    _setState(State::Decompressing);

    if (_decompressionJob == nullptr) {
        _decompressionJob = new QGCCompressionJob(this);
        connect(_decompressionJob, &QGCCompressionJob::progressChanged, this, &QGCFileDownload::decompressionProgress);
        connect(_decompressionJob, &QGCCompressionJob::finished, this, &QGCFileDownload::_onDecompressionFinished);
    }

    _decompressionJob->decompressFile(_localPath, decompressedPath);
}
