pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.FactControls
import QGroundControl.GPS

ColumnLayout {
    id: root

    required property SettingsFact password

    property bool _showPassword: false

    Layout.fillWidth: true
    visible: root.password.userVisible
    spacing: ScreenTools.defaultFontPixelHeight / 4

    RowLayout {
        Layout.fillWidth: true
        spacing: ScreenTools.defaultFontPixelWidth * 0.5

        LabelledFactTextField {
            Layout.fillWidth: true
            textFieldPreferredWidth: ScreenTools.defaultFontPixelWidth * 30
            label: root.password.label
            fact: root.password
            textField.echoMode: root._showPassword ? TextInput.Normal : TextInput.Password
        }

        QGCButton {
            Layout.alignment: Qt.AlignBottom
            text: root._showPassword ? qsTr("Hide") : qsTr("Show")
            onClicked: root._showPassword = !root._showPassword
        }
    }

    GPSDescriptionLabel {
        visible: text !== root.password.label
        text: root.password.shortDescription
    }
}
