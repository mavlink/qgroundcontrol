import QtQuick

import QGroundControl

/// What a readout of the video's health shows: the figures of the measured source or, while none is measured, what
/// keeps the video from playing.
QtObject {
    id: root

    property VideoManager videoManager: QGroundControl.videoManager

    readonly property VideoStreamController source: root.videoManager.measuredSource
    readonly property videoStreamStats stats: root.source.stats
    /// Video plays, or is wanted. "Disable when disarmed" takes hasVideo away while it holds, and the stream it keeps
    /// from playing is wanted all the same: "Restart Video" plays it.
    readonly property bool shown: root.stats.valid || root.videoManager.hasVideo
                                  || (root._noVideoReason === VideoManager.NoVideoReason.DisabledWhileDisarmed
                                      && root.videoManager.primaryStream.uri !== "")
    /// As the video view tells them apart, in fewer words.
    readonly property string stateText: {
        switch (root._noVideoReason) {
        case VideoManager.NoVideoReason.DisabledWhileDisarmed:
            return qsTr("Disabled while disarmed")
        case VideoManager.NoVideoReason.Stopped:
            return qsTr("Stopped")
        default:
            return root.videoManager.mainSource.reconnecting ? qsTr("Reconnecting") : qsTr("Waiting")
        }
    }

    readonly property int _noVideoReason: root.videoManager.noVideoReason
}
