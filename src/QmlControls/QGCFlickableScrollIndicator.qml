import QtQuick

import QGroundControl
import QGroundControl.Controls

Rectangle {
    id:         control
    z:          10
    color:      _flickable.indicatorColor
    opacity:    _opacity
    visible:    showIndicator
    state:      orientation == QGCFlickableScrollIndicator.Vertical ? "vertical" : "horizontal"

    /// Only true for content longer than a view that has a size. Otherwise the ratios below can divide by zero, and
    /// Qt's software renderer cannot draw a rectangle of infinite size.
    property bool showIndicator: false
    property int  orientation:   QGCFlickableScrollIndicator.Vertical

    enum Orientation {
        Vertical,
        Horizontal
    }

    property real _opacity:     0.5
    property var  _flickable:   parent

    states: [
            State {
                name: "vertical"
                AnchorChanges {
                    target:         control
                    anchors.right: _flickable.right
                }

                PropertyChanges {
                    target:         control
                    y:              control.showIndicator ? _flickable.height * (_flickable.contentY / _flickable.contentHeight) : 0
                    width:          ScreenTools.defaultFontPixelWidth / 2
                    height:         control.showIndicator ? _flickable.height * (_flickable.height / _flickable.contentHeight) : 0
                    showIndicator:  (_flickable.flickableDirection === Flickable.AutoFlickDirection ||
                                        _flickable.flickableDirection === Flickable.VerticalFlick ||
                                        _flickable.flickableDirection === Flickable.HorizontalAndVerticalFlick) &&
                                        (_flickable.height > 0) && (_flickable.contentHeight > _flickable.height)
                }
            },

            State {
                name: "horizontal"
                AnchorChanges {
                    target:         control
                    anchors.bottom: _flickable.bottom
                }

                PropertyChanges {
                    target:         control
                    x:              control.showIndicator ? _flickable.width * (_flickable.contentX / _flickable.contentWidth) : 0
                    height:         ScreenTools.defaultFontPixelWidth / 2
                    width:          control.showIndicator ? _flickable.width * (_flickable.width / _flickable.contentWidth) : 0
                    showIndicator:  (_flickable.flickableDirection === Flickable.AutoFlickDirection ||
                                        _flickable.flickableDirection === Flickable.HorizontalFlick ||
                                        _flickable.flickableDirection === Flickable.HorizontalAndVerticalFlick) &&
                                        (_flickable.width > 0) && (_flickable.contentWidth > _flickable.width)
                }
            }
        ]

    Component.onCompleted:  { if (animateOpacity) animateOpacity.restart() }
    onVisibleChanged:       { if (animateOpacity) animateOpacity.restart() }
    onHeightChanged:        { if (animateOpacity) animateOpacity.restart() }
    onWidthChanged:         { if (animateOpacity) animateOpacity.restart() }

    Connections {
        target: control._flickable
        function onMovementStarted()        { control.opacity = control._opacity }
        function onMovementEnded()          { animateOpacity.restart() }
        function onContentHeightChanged()   { animateOpacity.restart() }
    }

    NumberAnimation {
        id:            animateOpacity
        target:        control
        properties:    "opacity"
        from:          control._opacity
        to:            0.0
        duration:      2000
        easing.type:   Easing.InQuint
    }
}
