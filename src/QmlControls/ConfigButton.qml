import QGroundControl
import QGroundControl.Controls

SettingsButton {
    icon.color: setupComplete ? textColor : "red"

    property bool setupComplete: true

    // Clicks must not change checked, since the view can refuse to switch pages
    onCheckedChanged: checkable = false
}
