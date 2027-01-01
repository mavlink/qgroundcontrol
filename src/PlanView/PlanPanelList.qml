import QtQuick

import QGroundControl
import QGroundControl.Controls

/// List of a PlanListInspector which slides the row of currentIndex into view when the selection changes
QGCListView {
    id: root

    property real _previousHeight: 0

    signal itemActivated

    /// A far away row is approached from at most one list height, so the slide stays followable
    function _slideToCurrentItem() {
        slideAnimation.stop()
        const startY = contentY
        positionViewAtIndex(currentIndex, ListView.Contain)
        const endY = contentY
        if (endY === startY) {
            return
        }
        contentY = Math.max(endY - height, Math.min(startY, endY + height))
        slideAnimation.to = endY
        slideAnimation.start()
    }

    spacing: ScreenTools.defaultFontPixelHeight * 0.1

    // The built-in scrolling starts from the previous selection instead of from what is on screen
    highlightFollowsCurrentItem: false

    onCurrentIndexChanged:  _slideToCurrentItem()
    onMovementStarted:      slideAnimation.stop()

    // Scrolls to the selected row when the list first gets a height, and keeps it in view when the list shrinks. A row the user scrolled out of view stays there.
    onHeightChanged: {
        const wasInView = currentItem && currentItem.y < contentY + _previousHeight && currentItem.y + currentItem.height > contentY
        if (slideAnimation.running) {
            _slideToCurrentItem()
        } else if (wasInView || _previousHeight <= 0) {
            positionViewAtIndex(currentIndex, ListView.Contain)
        }
        _previousHeight = height
    }

    NumberAnimation {
        id: slideAnimation

        target:         root
        property:       "contentY"
        duration:       300
        easing.type:    Easing.OutCubic
    }

    // positionViewAtIndex does nothing before this
    Component.onCompleted: positionViewAtIndex(currentIndex, ListView.Contain)
}
