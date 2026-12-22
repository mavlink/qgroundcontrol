pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls

/// A new name saves immediately. Replacing a site asks first, and again if what would be saved or replaced changes.
QGCButton {
    id: root

    required property RTKSettings settings
    required property string siteName
    property bool survey: false
    readonly property bool replacing: settings.baseSiteNames.includes(siteName.trim())
    readonly property bool full: siteName.trim().length > 0 && !replacing && settings.baseSiteNames.length >= RTKSettings.MaxBaseSites
    property int _revision: 0

    signal saveRequested(string name)

    /// The position to save or the saved sites changed, so an open confirmation no longer describes them.
    function invalidateConfirmation() {
        ++_revision
    }

    function _confirmReplace(changed: bool) {
        const name = siteName.trim()
        const revision = _revision
        const question = qsTr("Replace the saved site “%1”?").arg(name)
        QGroundControl.showMessageDialog(root, qsTr("Replace Site"),
            changed ? qsTr("The position or the saved sites changed while you were deciding.") + " " + question : question,
            Dialog.Ok | Dialog.Cancel,
            () => {
                if (revision === _revision) {
                    saveRequested(name)
                } else if (visible && enabled && replacing) {
                    _confirmReplace(true)
                }
            })
    }

    Layout.fillWidth: true
    Layout.minimumWidth: 0
    wrapMode: Text.Wrap
    focusPolicy: Qt.StrongFocus
    text: replacing ? qsTr("Replace Site") : survey ? qsTr("Save Survey Position") : qsTr("Save Site")
    enabled: !full && (survey || siteName.trim().length > 0)
    onVisibleChanged: if (!visible) invalidateConfirmation()
    onClicked: {
        if (!visible || !enabled) {
            return
        }
        if (replacing) {
            _confirmReplace(false)
        } else {
            saveRequested(siteName.trim())
        }
    }

    Connections {
        target: root.settings
        function onBaseSitesChanged() { root.invalidateConfirmation() }
        function onFixedBasePositionChanged() { root.invalidateConfirmation() }
    }
}
