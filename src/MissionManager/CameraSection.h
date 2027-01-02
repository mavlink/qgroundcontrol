#pragma once

#include "Fact.h"
#include "Section.h"

#define VIDEO_CAPTURE_STATUS_INTERVAL 0.2  //-- Send capture status every 5 seconds

class PlanMasterController;
class CameraSectionTest;
class MissionItem;
class QmlObjectListModel;

class CameraSection : public Section
{
    Q_OBJECT

public:
    CameraSection(PlanMasterController* masterController, QObject* parent = nullptr);

    // These enum values must match the json meta data

    enum CameraAction
    {
        CameraActionNone,
        TakePhotosIntervalTime,
        TakePhotoIntervalDistance,
        StopTakingPhotos,
        TakeVideo,
        StopTakingVideo,
        TakePhoto
    };
    Q_ENUM(CameraAction)

    // clang-format off
    Q_PROPERTY(Fact* gimbalPitch                 READ gimbalPitch                 CONSTANT)
    Q_PROPERTY(Fact* gimbalYaw                   READ gimbalYaw                   CONSTANT)
    Q_PROPERTY(Fact* cameraAction                READ cameraAction                CONSTANT)
    Q_PROPERTY(Fact* cameraPhotoIntervalTime     READ cameraPhotoIntervalTime     CONSTANT)
    Q_PROPERTY(Fact* cameraPhotoIntervalDistance READ cameraPhotoIntervalDistance CONSTANT)
    Q_PROPERTY(Fact* cameraMode                  READ cameraMode                  CONSTANT)  ///< MAV_CMD_SET_CAMERA_MODE.param2

    // Whether to offer each setting, as the firmware supports its commands or the plan already uses it. The section is supported if any of these is.
    Q_PROPERTY(bool cameraActionSupported READ cameraActionSupported NOTIFY supportedChanged)
    Q_PROPERTY(bool cameraModeSupported   READ cameraModeSupported   NOTIFY supportedChanged)
    Q_PROPERTY(bool gimbalSupported       READ gimbalSupported       NOTIFY supportedChanged)

    Q_PROPERTY(bool specifyGimbal     READ specifyGimbal     WRITE setSpecifyGimbal     NOTIFY specifyGimbalChanged)
    Q_PROPERTY(bool specifyCameraMode READ specifyCameraMode WRITE setSpecifyCameraMode NOTIFY specifyCameraModeChanged)
    // clang-format on

    bool specifyGimbal(void) const { return _specifyGimbal; }
    Fact* gimbalYaw(void) { return &_gimbalYawFact; }
    Fact* gimbalPitch(void) { return &_gimbalPitchFact; }
    Fact* cameraAction(void) { return &_cameraActionFact; }
    Fact* cameraPhotoIntervalTime(void) { return &_cameraPhotoIntervalTimeFact; }
    Fact* cameraPhotoIntervalDistance(void) { return &_cameraPhotoIntervalDistanceFact; }
    bool cameraActionSupported(void) const;
    bool cameraModeSupported(void) const;
    bool gimbalSupported(void) const;
    bool specifyCameraMode(void) const { return _specifyCameraMode; }
    Fact* cameraMode(void) { return &_cameraModeFact; }

    void setSpecifyGimbal(bool specifyGimbal);
    void setSpecifyCameraMode(bool specifyCameraMode);

    ///< @return The gimbal yaw specified by this item, NaN if not specified
    double specifiedGimbalYaw(void) const;

    ///< @return The gimbal pitch specified by this item, NaN if not specified
    double specifiedGimbalPitch(void) const;

    static bool scanStopTakingPhotos(QmlObjectListModel* visualItems, int scanIndex, bool removeScannedItems);
    static bool scanStopTakingVideo(QmlObjectListModel* visualItems, int scanIndex, bool removeScannedItems);
    static void appendStopTakingPhotos(QList<MissionItem*>& items, int& seqNum, QObject* missionItemParent);
    static void appendStopTakingVideo(QList<MissionItem*>& items, int& seqNum, QObject* missionItemParent);
    static int stopTakingPhotosCommandCount(void) { return 2; }
    static int stopTakingVideoCommandCount(void) { return 1; }

    // Overrides from Section
    bool available(void) const override { return _available; }
    bool supported(void) const override { return cameraActionSupported() || cameraModeSupported() || gimbalSupported(); }
    bool dirty(void) const override { return _dirty; }
    void setAvailable(bool available) override;
    void setDirty(bool dirty) override;
    bool scanForSection(QmlObjectListModel* visualItems, int scanIndex) override;
    void appendSectionItems(QList<MissionItem*>& items, QObject* missionItemParent, int& seqNum) override;
    int itemCount(void) const override;
    bool settingsSpecified(void) const override { return _settingsSpecified; }

signals:
    bool specifyGimbalChanged(bool specifyGimbal);
    bool specifyCameraModeChanged(bool specifyCameraMode);
    void specifiedGimbalYawChanged(double gimbalYaw);
    void specifiedGimbalPitchChanged(double gimbalPitch);

private slots:
    void _setDirty(void);
    void _setDirtyAndUpdateItemCount(void);
    void _updateSpecifiedGimbalYaw(void);
    void _updateSpecifiedGimbalPitch(void);
    void _specifyChanged(void);
    void _updateSettingsSpecified(void);
    void _cameraActionChanged(void);
    void _dirtyIfSpecified(void);

private:
    bool _scanGimbal(QmlObjectListModel* visualItems, int scanIndex);
    bool _scanTakePhoto(QmlObjectListModel* visualItems, int scanIndex);
    bool _scanTakePhotosIntervalTime(QmlObjectListModel* visualItems, int scanIndex);
    bool _scanTriggerStartDistance(QmlObjectListModel* visualItems, int scanIndex);
    bool _scanTriggerStopDistance(QmlObjectListModel* visualItems, int scanIndex);
    bool _scanTakeVideo(QmlObjectListModel* visualItems, int scanIndex);
    bool _scanSetCameraMode(QmlObjectListModel* visualItems, int scanIndex);

    bool _available;
    bool _settingsSpecified;
    bool _specifyGimbal;
    bool _specifyCameraMode;
    Fact _gimbalYawFact;
    Fact _gimbalPitchFact;
    Fact _cameraActionFact;
    Fact _cameraPhotoIntervalDistanceFact;
    Fact _cameraPhotoIntervalTimeFact;
    Fact _cameraModeFact;
    int _takePhotoSequence;
    bool _dirty;

    static QMap<QString, FactMetaData*> _metaDataMap;

    static constexpr const char* _gimbalPitchName = "GimbalPitch";
    static constexpr const char* _gimbalYawName = "GimbalYaw";
    static constexpr const char* _cameraActionName = "CameraAction";
    static constexpr const char* _cameraPhotoIntervalDistanceName = "CameraPhotoIntervalDistance";
    static constexpr const char* _cameraPhotoIntervalTimeName = "CameraPhotoIntervalTime";
    static constexpr const char* _cameraModeName = "CameraMode";

    friend CameraSectionTest;
};
