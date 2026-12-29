import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// File or folder browser control for a string-valued Fact.
/// Shows a label, the current path (or a default placeholder), and a
/// "Browse" button that opens a file dialog. A chosen file can be cleared again.
///
/// Properties:
///   fact         - The string Fact whose rawValue stores the path (required).
///   label        - Display label (defaults to fact.shortDescription).
///   dialogTitle  - Title for the file dialog (defaults to label).
///   selectFolder - true to browse folders, false for files (default true).
///   folder       - Folder that the dialog opens in (defaults to the chosen folder). Choosing a
///                  file on mobile needs it: that dialog shows the files of this folder only.
///   nameFilters  - Name filters for file browsing (simple wildcards only).
///   defaultText  - Placeholder shown when the Fact value is empty.
RowLayout {
    id:      root

    property string label:          fact.shortDescription
    property Fact   fact
    property string dialogTitle:    label
    property bool   selectFolder:   true
    property string folder:         selectFolder ? fact.rawValue : ""
    property var    nameFilters:    []
    property string defaultText:    qsTr("<not set>")

    spacing: ScreenTools.defaultFontPixelWidth * 2

    ColumnLayout {
        Layout.fillWidth:    true
        Layout.minimumWidth: 0
        spacing:             0

        QGCLabel {
            Layout.fillWidth:   true
            text:               root.label
        }

        QGCLabel {
            Layout.fillWidth:   true
            font.pointSize:     ScreenTools.smallFontPointSize
            text:               root.fact.rawValue === "" ? root.defaultText : root.fact.value
            elide:              Text.ElideMiddle
        }
    }

    QGCButton {
        objectName: "factBrowseClearButton"
        text:       qsTr("Clear")
        visible:    !root.selectFolder && root.fact.rawValue !== ""
        onClicked:  root.fact.rawValue = ""
    }

    QGCButton {
        objectName: "factBrowseButton"
        text:       qsTr("Browse")
        onClicked:  _browseDialog.openForLoad()

        QGCFileDialog {
            id:                 _browseDialog
            title:              root.dialogTitle
            folder:             root.folder
            selectFolder:       root.selectFolder
            nameFilters:        root.nameFilters
            onAcceptedForLoad:  (file) => root.fact.rawValue = file
        }
    }
}
