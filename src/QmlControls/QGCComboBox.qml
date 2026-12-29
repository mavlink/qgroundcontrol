import QtQuick
import QtQuick.Window
import QtQuick.Controls
import QtQuick.Templates as T

import QGroundControl
import QGroundControl.Controls

T.ComboBox {
    property bool sizeToContents: false
    property string alternateText: ""
    /// Where the button's text is shortened when it is wider than the button
    property alias labelElide: text.elide
    /// Where a popup entry is shortened when it is wider than the popup. Text.ElideNone lets the popup's edge cut it.
    property int popupElide: Text.ElideNone

    id: control
    padding: ScreenTools.comboBoxPadding
    topPadding: ScreenTools.controlVerticalPadding
    bottomPadding: ScreenTools.controlVerticalPadding
    spacing: ScreenTools.defaultFontPixelWidth
    font.pointSize: ScreenTools.defaultFontPointSize
    font.family: ScreenTools.normalFontFamily
    implicitWidth: Math.max(background.implicitWidth,
                            (control.sizeToContents ? _largestTextWidth : contentItem.implicitWidth) + leftPadding + rightPadding + padding)
    implicitHeight: Math.max(background.implicitHeight,
                             Math.max(contentItem.implicitHeight, indicator ? indicator.implicitHeight : 0) + topPadding + bottomPadding)
    baselineOffset: contentItem.y + text.baselineOffset
    leftPadding: padding + (!control.mirrored || !indicator || !indicator.visible ? 0 : indicator.width + spacing)
    rightPadding: padding + (control.mirrored || !indicator || !indicator.visible ? 0 : indicator.width)

    property real _popupWidth: width
    property real _largestTextWidth: 0
    property bool _onCompleted: false
    property bool _showHighlight: enabled && (pressed || hovered || popup.visible)

    QGCPalette { id: qgcPal; colorGroupEnabled: enabled }

    TextMetrics {
        id: textMetrics
        font.family: control.font.family
        font.pointSize: control.font.pointSize
    }

    ItemDelegate {
        id: itemDelegateMetrics
        visible: false
        font.family: control.font.family
        font.pointSize: control.font.pointSize
    }

    function _calcPopupWidth() {
        if (_onCompleted && sizeToContents && control.count > 0) {
            _largestTextWidth = 0
            for (let i = 0; i < control.count; i++) {
                textMetrics.text = control.textAt(i)
                _largestTextWidth = Math.max(textMetrics.width, _largestTextWidth)
            }
            _popupWidth = _largestTextWidth + itemDelegateMetrics.leftPadding + itemDelegateMetrics.rightPadding
        }
    }

    onModelChanged: _calcPopupWidth()
    onCountChanged: _calcPopupWidth()

    Component.onCompleted: {
        _onCompleted = true
        _calcPopupWidth()
    }

    // The items in the popup
    delegate: ItemDelegate {
        width: _popupWidth
        height: Math.round(popupItemMetrics.height * 1.75)

        property string _text: control.textRole ?
                                    (model.hasOwnProperty(control.textRole) ? model[control.textRole] : modelData[control.textRole]) :
                                    modelData

        TextMetrics {
            id: popupItemMetrics
            font: control.font
            text: _text
        }

        contentItem: Text {
            text: _text
            font: control.font
            color: qgcPal.textPrimary
            verticalAlignment: Text.AlignVCenter
            elide: control.popupElide
            textFormat: Text.PlainText
        }

        background: Rectangle {
            color: control.currentIndex === index ? qgcPal.accentSubtle : (highlighted ? qgcPal.windowCard : qgcPal.windowPanel)
            border.width: control.currentIndex === index ? 1 : 0
            border.color: qgcPal.accent
        }

        highlighted: control.highlightedIndex === index
    }

    indicator: QGCColoredImage {
        anchors.rightMargin: control.padding
        anchors.right: parent.right
        anchors.verticalCenter: parent.verticalCenter
        height: ScreenTools.defaultFontPixelWidth
        width: height
        source: "/qmlimages/arrow-down.png"
        color: qgcPal.textPrimary
    }

    // The label of the button
    contentItem: QGCLabel {
        id: text
        text: control.alternateText === "" ? control.currentText : control.alternateText
        font: control.font
        color: qgcPal.textPrimary
        elide: Text.ElideRight
        textFormat: Text.PlainText
    }

    background: Rectangle {
        color: qgcPal.windowInset
        border.color: _showHighlight ? qgcPal.accent : qgcPal.borderSubtle
        border.width: 1
        radius: ScreenTools.defaultBorderRadius
    }

    popup: T.Popup {
        x: Math.max(-_controlPos.x, Math.min(control.width - _popupWidth, control.Window.width - _controlPos.x - _popupWidth))
        y: _openAbove ? -height : control.height
        width: _popupWidth
        height: Math.min(contentItem.implicitHeight, _openAbove ? _spaceAbove : _spaceBelow)
        topMargin: 6
        bottomMargin: 6

        // Set on each opening: a binding to mapToItem() would not follow a control that moves within the window
        property point          _controlPos
        readonly property real  _spaceBelow:    Math.max(0, control.Window.height - _controlPos.y - control.height - bottomMargin)
        readonly property real  _spaceAbove:    Math.max(0, _controlPos.y - topMargin)
        readonly property bool  _openAbove:     contentItem.implicitHeight > _spaceBelow && _spaceAbove > _spaceBelow

        onAboutToShow: _controlPos = control.mapToItem(null, 0, 0)

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: control.delegateModel
            currentIndex: control.highlightedIndex
            highlightMoveDuration: 0

            Rectangle {
                z: 10
                width: parent.width
                height: parent.height
                color: "transparent"
                border.color: qgcPal.borderSubtle
            }

            T.ScrollIndicator.vertical: ScrollIndicator { }
        }

        background: Rectangle {
            color: qgcPal.windowPanel
        }
    }
}
