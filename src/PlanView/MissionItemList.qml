import QtQuick

import QGroundControl
import QGroundControl.Controls

/// List of the mission's visual items. Selecting a row makes it the current plan view item.
PlanPanelList {
    id: root

    required property var missionController

    objectName:     "planPanel_missionList"
    model:          missionController.visualItems
    currentIndex:   missionController.currentPlanViewVIIndex

    delegate: MissionItemRow {
        required property var model

        width:  root.width
        object: model.object

        onClicked: {
            if (!mainWindow.allowViewSwitch()) {
                return
            }
            root.missionController.setCurrentPlanViewSeqNum(object.sequenceNumber, false)
            root.itemActivated()
        }
    }
}
