pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// A new name saves immediately. Replacing a site requires a second click on the same result.
QGCButton {
    id: root

    required property RTKSettings settings
    required property string siteName
    property bool survey: false
    readonly property bool replacing: settings.baseSiteNames.includes(siteName.trim())
    readonly property bool full: siteName.trim().length > 0 && !replacing && settings.baseSiteNames.length >= RTKSettings.MaxBaseSites
    property bool _confirming: false

    signal saveRequested(string name)

    function cancelConfirmation() {
        _confirming = false
    }

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    wrapMode: Text.Wrap
    focusPolicy: Qt.StrongFocus
    text: _confirming ? qsTr("Confirm Replace") : replacing ? qsTr("Replace Site")
          : survey ? qsTr("Save Survey Position") : qsTr("Save Site")
    enabled: !full && (survey || siteName.trim().length > 0)
    onSiteNameChanged: cancelConfirmation()
    onActiveFocusChanged: if (!activeFocus) cancelConfirmation()
    onVisibleChanged: if (!visible) cancelConfirmation()
    onClicked: {
        if (!visible || !enabled) {
            return
        }
        if (replacing && !_confirming) {
            _confirming = true
            return
        }
        cancelConfirmation()
        saveRequested(siteName.trim())
    }

    Connections {
        target: root.settings
        function onBaseSitesChanged() { root.cancelConfirmation() }
        function onFixedBasePositionChanged() { root.cancelConfirmation() }
    }
}
