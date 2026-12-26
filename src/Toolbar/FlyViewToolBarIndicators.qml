import QtQuick

import QGroundControl
import QGroundControl.Controls

Item {
    objectName:    "flyViewToolBarIndicators"
    implicitWidth: mainLayout.width + ScreenTools.toolbarMargin

    property var _activeVehicle: QGroundControl.multiVehicleManager.activeVehicle

    Row {
        id:                 mainLayout
        anchors.margins:    ScreenTools.toolbarMargin
        anchors.right:      parent.right
        anchors.top:        parent.top
        anchors.bottom:     parent.bottom
        spacing:            ScreenTools.defaultFontPixelWidth * 1.75

        Repeater {
            id:     appRepeater
            model:  QGroundControl.corePlugin.toolBarIndicators
            Loader {
                anchors.top:        parent.top
                anchors.bottom:     parent.bottom
                source:             modelData
                visible:            item.showIndicator
            }
        }

        Repeater {
            id:     toolIndicatorsRepeater
            model:  _activeVehicle ? _activeVehicle.toolIndicators : []

            Loader {
                anchors.top:        parent.top
                anchors.bottom:     parent.bottom
                source:             modelData
                visible:            item.showIndicator
            }
        }
    }
}
