import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// Keep long values inside the GPS status panel, aligned with the other values.
RowLayout {
    property alias label: rowLabel.text
    property alias labelText: rowValue.text
    property alias labelWrapMode: rowValue.wrapMode

    spacing: ScreenTools.defaultFontPixelWidth * 2

    QGCLabel {
        id: rowLabel
        textFormat: Text.PlainText
    }

    GPSNoteLabel {
        id: rowValue
        horizontalAlignment: Text.AlignRight
    }
}
