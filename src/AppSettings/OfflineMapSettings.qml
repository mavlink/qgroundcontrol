import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.QGCMapEngineManager

/// Offline map tile set management: list, add, import, export, and progress display.
/// Self-contained component including all dialogs needed for offline map operations.
Item {
    id: root
    implicitHeight: mainLayout.implicitHeight

    property var _mapEngineManager: QGroundControl.mapEngineManager
    property var _appSettings:      QGroundControl.settingsManager.appSettings
    property bool _currentlyImportOrExporting: _mapEngineManager.importAction === QGCMapEngineManager.ImportAction.ActionExporting ||
                                               _mapEngineManager.importAction === QGCMapEngineManager.ImportAction.ActionImporting

    Component.onCompleted: _mapEngineManager.loadTileSets()

    Connections {
        target:                 _mapEngineManager
        function onErrorMessageChanged() { errorDialogFactory.open() }
    }

    ColumnLayout {
        id:    mainLayout
        width: parent.width

        QGCGroupBox {
            Layout.fillWidth:   true
            heading:            qsTr("Offline Maps")
            headingDescription: qsTr("Download map tiles for use when offline")

            Repeater {
                model: _mapEngineManager.tileSets

                OfflineMapInfo {
                    tileSet:    object
                    // An import replaces the listed sets when it ends, which would leave an open editor without its set
                    enabled:    !object.deleting && !_currentlyImportOrExporting
                    onClicked:  offlineMapEditorComponent.createObject(mainWindow.contentItem, { tileSet: object }).showInfo()
                }
            }

            LabelledButton {
                label:      qsTr("Add New Set")
                buttonText: qsTr("Add")
                buttonObjectName: "offlineMaps_addButton"
                enabled:    !_currentlyImportOrExporting
                onClicked:  offlineMapEditorComponent.createObject(mainWindow.contentItem).addNewSet()
            }

            LabelledButton {
                label:      qsTr("Import Map Tiles")
                buttonText: qsTr("Import")
                buttonObjectName: "offlineMaps_importButton"
                visible:    QGroundControl.corePlugin.options.showOfflineMapImport
                enabled:    !_currentlyImportOrExporting
                onClicked: {
                    _mapEngineManager.importAction = QGCMapEngineManager.ImportAction.ActionNone
                    importDialogFactory.open()
                }
            }

            LabelledButton {
                label:      qsTr("Export Map Tiles")
                buttonText: qsTr("Export")
                buttonObjectName: "offlineMaps_exportButton"
                visible:    QGroundControl.corePlugin.options.showOfflineMapExport
                enabled:    !_currentlyImportOrExporting
                onClicked:  exportDialogFactory.open()
            }

            RowLayout {
                spacing: ScreenTools.defaultFontPixelWidth
                visible: _currentlyImportOrExporting

                QGCLabel {
                    objectName:         "offlineMaps_progressLabel"
                    Layout.fillWidth:   true
                    text:               _mapEngineManager.importAction === QGCMapEngineManager.ImportAction.ActionExporting ? qsTr("Exporting") : qsTr("Importing")
                    font.bold:          true
                }
                ProgressBar {
                    width:  ScreenTools.defaultFontPixelWidth * 25
                    from:   0
                    to:     100
                    value:  _mapEngineManager.actionProgress
                }
            }
        }
    }

    QGCFileDialog {
        id:             fileDialog
        objectName:     "offlineMaps_fileDialog"
        folder:         _appSettings.missionSavePath
        defaultSuffix:  _appSettings.tilesetFileExtension

        onAcceptedForSave: (file) => {
            close()
            _mapEngineManager.exportSets(file)
        }

        onAcceptedForLoad: (file) => {
            close()
            _mapEngineManager.importSets(file)
        }
    }

    QGCPopupDialogFactory {
        id: exportDialogFactory
        dialogComponent: exportDialogComponent
    }

    Component {
        id: exportDialogComponent

        QGCPopupDialog {
            title:      qsTr("Export Selected Tile Sets")
            buttons:    Dialog.Ok | Dialog.Cancel

            onAccepted: {
                close()
                fileDialog.title = qsTr("Export Tiles")
                fileDialog.nameFilters = [ qsTr("Tile Sets") + " (*.%1)".arg(_appSettings.tilesetFileExtension) ]
                fileDialog.openForSave()
            }

            ColumnLayout {
                spacing: ScreenTools.defaultFontPixelWidth / 2

                Repeater {
                    model: _mapEngineManager.tileSets

                    QGCCheckBox {
                        objectName: "offlineMaps_exportCheckbox_" + object.name
                        text:       object.name
                        checked:    object.selected
                        onClicked:  object.selected = checked
                    }
                }
            }
        }
    }

    QGCPopupDialogFactory {
        id: importDialogFactory
        dialogComponent: importDialogComponent
    }

    Component {
        id: importDialogComponent

        QGCPopupDialog {
            title:      qsTr("Import TileSets")
            buttons:    Dialog.Ok | Dialog.Cancel

            onAccepted: {
                close()
                fileDialog.title = qsTr("Import Tiles")
                fileDialog.nameFilters = [ qsTr("Tile Sets and MBTiles") + " (*.%1 *.mbtiles *.zip)".arg(_appSettings.tilesetFileExtension) ]
                fileDialog.openForLoad()
            }

            ColumnLayout {
                spacing: ScreenTools.defaultFontPixelWidth / 2

                QGCRadioButton {
                    objectName: "offlineMaps_importAppendRadio"
                    text:       qsTr("Append to existing sets")
                    checked:    !_mapEngineManager.importReplace
                    onClicked:  _mapEngineManager.importReplace = !checked
                }
                QGCRadioButton {
                    objectName: "offlineMaps_importReplaceRadio"
                    text:       qsTr("Replace existing sets")
                    checked:    _mapEngineManager.importReplace
                    onClicked:  _mapEngineManager.importReplace = checked
                }
            }
        }
    }

    QGCPopupDialogFactory {
        id: errorDialogFactory
        dialogComponent: errorDialogComponent
    }

    Component {
        id: errorDialogComponent

        QGCSimpleMessageDialog {
            title:      qsTr("Error Message")
            text:       _mapEngineManager.errorMessage
            buttons:    Dialog.Close
        }
    }

    Component {
        id: offlineMapEditorComponent

        OfflineMapEditor {
            id:             offlineMapEditor
            objectName:     "offlineMapEditor"
            anchors.fill:   parent
            z:              QGroundControl.zOrderTopMost
        }
    }
}
