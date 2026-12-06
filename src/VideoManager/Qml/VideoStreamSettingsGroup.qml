import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FactControls

// How a network stream is received: Low Latency Mode or, without it, the RTP jitter latency of GStreamer or of the
// experimental FFmpeg backend, and whether GStreamer plays an RTSP stream's audio. Shown only for a network stream.
QGCGroupBox {
    id: root

    readonly property VideoSettings _videoSettings: QGroundControl.settingsManager.videoSettings

    heading: qsTr("Video Stream")
    visible: QGroundControl.videoManager.isStreamSource

    FactCheckBoxSlider {
        objectName:         "videoLowLatencyMode"
        text:               qsTr("Low Latency Mode")
        fact:               root._videoSettings.lowLatencyMode
        visible:            fact.userVisible
        Layout.fillWidth:   true
    }

    LabelledFactTextField {
        objectName: "videoRtpJitterLatency"
        label:      qsTr("RTP jitter latency")
        fact:       root._videoSettings.rtpJitterLatencyMs
        // Of the backends that take it (VideoSettings::backendTakesDecoderSettings()), not of Qt Multimedia's.
        visible:    fact.userVisible && !root._videoSettings.lowLatencyMode.rawValue
                    && root._videoSettings.backendTakesDecoderSettings(root._videoSettings.videoBackend.rawValue)
    }

    FactCheckBoxSlider {
        objectName:         "videoAudioEnabled"
        text:               qsTr("Play Audio (RTSP)")
        fact:               root._videoSettings.audioEnabled
        // Only the GStreamer backend plays audio.
        visible:            fact.userVisible
                            && root._videoSettings.videoBackend.rawValue === VideoSettings.VideoBackendGStreamer
        Layout.fillWidth:   true
    }
}
