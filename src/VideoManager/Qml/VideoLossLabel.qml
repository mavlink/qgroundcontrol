import QtQuick

import QGroundControl

// Over the picture of a stream that isn't live, which must not pass for live: lost, or without a new frame for a while.
VideoStatusLabel {
    id: root

    /// The source whose picture is shown.
    required property VideoStreamController stream

    text:       root.stream.reconnecting ? qsTr("VIDEO LOST - RECONNECTING") : qsTr("VIDEO FROZEN")
    visible:    root.stream.reconnecting || root.stream.frozen
}
