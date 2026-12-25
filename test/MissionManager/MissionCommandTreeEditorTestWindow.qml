import QtQuick
import QtQuick.Controls
import QtQuick.Window

import QGroundControl
import QGroundControl.Controls

ApplicationWindow {
    id:         _root
    visible:    true
    visibility: Qt.WindowFullScreen
    color:      qgcPal.window

    property real editorWidth:          ScreenTools.defaultFontPixelWidth * 30
    property int  loadedEditorCount:    0

    QGCPalette { id: qgcPal; colorGroupEnabled: true }

    Flow {
        anchors.fill: parent

        Repeater {
            model: missionItems

            Column {
                QGCLabel { text: modelData.commandName; color: "black" }

                Loader {
                    id:         editorLoader
                    onLoaded:   _root.loadedEditorCount++
                    Component.onCompleted: {
                        editorLoader.setSource(modelData.editorQml, {
                            missionItem:    modelData,
                            availableWidth: editorWidth
                        })
                    }
                }
            }
        }
    }
}
