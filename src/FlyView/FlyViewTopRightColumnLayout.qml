import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FlyView
import QGroundControl.FlightMap

ColumnLayout {
    /// Whether there are controls to show. From the camera, not visible: that reads false while the host hides them
    readonly property bool available: photoVideoControlLoader.item?.available ?? false

    spacing: ScreenTools.defaultFontPixelHeight / 2

    // We use a Loader to load the photoVideoControlComponent only when we have an active vehicle and a camera manager.
    // This make it easier to implement PhotoVideoControl without having to check for the mavlink camera
    // to be null all over the place
    Loader {
        id:                 photoVideoControlLoader
        Layout.alignment:   Qt.AlignRight
        sourceComponent:    globals.activeVehicle && globals.activeVehicle.cameraManager ? photoVideoControlComponent : undefined

        Component {
            id: photoVideoControlComponent

            PhotoVideoControl {
                cameraStripShown: true
            }
        }
    }
}
