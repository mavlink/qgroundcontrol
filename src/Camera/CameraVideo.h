#pragma once

#include <QtCore/QObject>

/// The local video controls used when the camera itself cannot capture a photo or record video.
class CameraVideo : public QObject
{
    Q_OBJECT

public:
    using QObject::QObject;

    using Provider = CameraVideo* (*)();
    static void setProvider(Provider provider) { _provider = provider; }
    static CameraVideo* instance() { return _provider ? _provider() : nullptr; }

    virtual bool hasVideo() const = 0;
    virtual bool decoding() const = 0;
    virtual bool recording() const = 0;
    virtual void grabImage() = 0;
    virtual void startRecording() = 0;
    virtual void stopRecording() = 0;

signals:
    void hasVideoChanged();
    void decodingChanged();
    void recordingChanged(bool recording);

private:
    static inline Provider _provider = nullptr;
};
