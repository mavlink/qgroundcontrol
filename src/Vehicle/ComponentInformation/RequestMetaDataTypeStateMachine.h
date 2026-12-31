#pragma once

#include <optional>

#include "MAVLinkEnums.h"
#include "MAVLinkMessageType.h"
#include "VehicleStateMachine.h"
#include "VehicleTypes.h"

class FTPManager;
class RequestMessageCoordinator;
class ComponentInformationManager;
class CompInfo;
class AsyncFunctionState;
class CompletionWaitState;
class QGCState;

class RequestMetaDataTypeStateMachine : public VehicleStateMachine
{
    Q_OBJECT

public:
    /// How long a state waits, in milliseconds, before the sequence goes on without what it asked for
    struct Timeouts
    {
        int compInfoRequest;
        int metaDataDownload;
        int translation;
        /// How long an FTP download runs before its projected duration is trusted to abort it as too slow
        int slowDownloadCheck;
    };

    /// Vehicle gives a message request up by itself, after three command attempts and the wait for the message
    /// at the latest (about 6.7 s). The request timeout is a backstop above that.
    static constexpr Timeouts defaultTimeouts{8000, 30000, 15000, 5000};

    explicit RequestMetaDataTypeStateMachine(ComponentInformationManager* compMgr, QObject* parent = nullptr, const Timeouts& timeouts = defaultTimeouts,
                                             RuntimeScheduler* scheduler = nullptr);
    ~RequestMetaDataTypeStateMachine() override;

    void request(CompInfo* compInfo);
    QString typeToString() const;
    CompInfo* compInfo() const { return _compInfo; }
    ComponentInformationManager* compMgr() const { return _compMgr; }

signals:
    void requestComplete();

private:
    void _createStates(const Timeouts& timeouts);
    void _wireTransitions();
    void _wireTimeoutHandling();

    RequestMessageCoordinator* _requestCoordinator() const;
    FTPManager* _ftpManager() const;

    // State entry/action functions
    void _requestCompInfo();
    void _requestCompInfoDeprecated();
    void _requestMetaDataJson();
    void _requestMetaDataJsonFallback();
    void _requestTranslationJson();
    void _requestTranslate();
    void _completeRequest();

    // Skip predicates
    bool _shouldSkipCompInfoRequest() const;
    bool _shouldSkipDeprecatedRequest() const;
    bool _shouldSkipFallback() const;
    bool _shouldSkipTranslation() const;

    // Download helpers
    void _requestFile(CompletionWaitState* state, const QString& cacheFileTag, bool crcValid, const QString& uri, QString& outputFileName, bool trackMetadataSource);
    QString _downloadCompleteJsonWorker(const QString& jsonFileName, const QString& cacheFileTag, bool crcValid);
    void _ftpDownloadProgress(float progress);
    static bool _uriIsMAVLinkFTP(const QString& uri);
    static QString _uriForLogging(const QString& uri);

    // What a state that is left gives up, so that nothing of it reaches a later state
    void _cancelMessageRequest();
    void _cancelTransfer();

    enum class MetadataSource
    {
        None,
        Cache,
        FTP,
        HTTP,
    };
    static const char* _metadataSourceToString(MetadataSource source);

    // Message result handlers
    void _handleCompMetadataResult(MAV_RESULT result, const mavlink_message_t& message);
    void _handleCompInfoResult(MAV_RESULT result, VehicleTypes::RequestMessageResultHandlerFailureCode_t failureCode, const mavlink_message_t& message);

    /// A download of this machine that has started and not ended
    enum class Transfer
    {
        None,
        Ftp,
        Http,
    };

    ComponentInformationManager* _compMgr = nullptr;
    CompInfo* _compInfo = nullptr;

    // Download state
    QString _jsonMetadataFileName;
    QString _jsonMetadataTranslatedFileName;
    bool _jsonMetadataCrcValid = false;
    QString _jsonTranslationFileName;

    const int _slowDownloadCheckMs;
    Transfer _transferInFlight = Transfer::None;
    std::optional<qint64> _firstFtpProgressMs;
    MetadataSource _metadataSource = MetadataSource::None;
    QString _metadataUri;
    bool _metadataIsFallback = false;

    // State pointers
    AsyncFunctionState* _stateRequestCompInfo = nullptr;
    AsyncFunctionState* _stateRequestDeprecated = nullptr;
    AsyncFunctionState* _stateRequestMetaDataJson = nullptr;
    AsyncFunctionState* _stateRequestMetaDataJsonFallback = nullptr;
    AsyncFunctionState* _stateRequestTranslationJson = nullptr;
    AsyncFunctionState* _stateRequestTranslate = nullptr;
    QGCState* _stateComplete = nullptr;
    QGCFinalState* _stateFinal = nullptr;
};
