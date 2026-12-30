import QtQuick
import QtQuick.Controls

import QGroundControl
import QGroundControl.Controls

/// Stands in for MainWindow.qml around a component under test: it has the names that the application's QML takes from
/// there, and shows the message dialogs asked for.
ApplicationWindow {
    id: mainWindow

    function allowViewSwitch(previousValidationErrorCount = 0) {
        return globals.validationErrorCount <= previousValidationErrorCount
    }

    color: QGroundControl.globalPalette.window

    QtObject {
        id: globals
        objectName: "globals"

        readonly property var activeVehicle: QGroundControl.multiVehicleManager.activeVehicle
        property int validationErrorCount: 0
        property string navigationBlockedReason: ""
    }

    Component {
        id: messageDialogComponent

        QGCSimpleMessageDialog { }
    }

    Connections {
        target: QGroundControl

        function onShowMessageDialogRequested(owner, title, text, buttons, acceptFunction, closeFunction) {
            const dialog = messageDialogComponent.createObject(owner, { title, text, buttons, acceptFunction, closeFunction }) as QGCSimpleMessageDialog
            dialog.open()
        }
    }
}
