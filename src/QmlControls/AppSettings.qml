import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

import QGroundControl
import QGroundControl.Controls
import QGroundControl.AppSettings

Rectangle {
    id:     settingsView
    color:  qgcPal.window
    z:      QGroundControl.zOrderTopMost

    readonly property real _defaultTextHeight:  ScreenTools.defaultFontPixelHeight
    readonly property real _defaultTextWidth:   ScreenTools.defaultFontPixelWidth
    readonly property real _horizontalMargin:   _defaultTextWidth / 2
    readonly property real _verticalMargin:     _defaultTextHeight / 2

    property bool _first: true
    property int  _selectedPageIndex: -1
    property string _searchQuery: ""
    property real   _fullListWidth: 0   // Button column width with no search active

    Binding on _fullListWidth {
        when: settingsView._searchQuery.trim() === ""
        value: buttonColumn.implicitWidth
        restoreMode: Binding.RestoreNone
    }

    function _pageSections(entry) {
        return entry && typeof entry.sections === "function" ? entry.sections() : []
    }

    function _pageAvailable(entry) {
        if (!entry || entry.name === "Divider" ||
                (typeof entry.pageVisible === "function" && !entry.pageVisible())) {
            return false
        }

        var sections = _pageSections(entry)
        return sections.length === 0 || sections.some(function(section) { return section.visible })
    }

    // The entries up to the next divider or heading include a page to show
    function _groupHasPage(dividerIndex) {
        for (let i = dividerIndex + 1; i < settingsPagesModel.count; i++) {
            const entry = settingsPagesModel.get(i)
            if (entry.name === "Divider") {
                return false
            }
            if (_pageAvailable(entry) && _pageMatchesSearch(i)) {
                return true
            }
        }
        return false
    }

    // A heading shows whenever its group has a page. A plain divider also needs a page above it.
    function _dividerVisible(dividerIndex, heading) {
        if (!_groupHasPage(dividerIndex)) {
            return false
        }
        if (heading !== "") {
            return true
        }
        for (let i = 0; i < dividerIndex; i++) {
            if (_pageAvailable(settingsPagesModel.get(i)) && _pageMatchesSearch(i)) {
                return true
            }
        }
        return false
    }

    // Search: returns array of matching section indices for a page, or empty if no match
    function _matchingSections(pageIndex) {
        var query = _searchQuery.toLowerCase().trim()
        if (query === "") return []  // empty = no filtering

        var entry = settingsPagesModel.get(pageIndex)
        if (!_pageAvailable(entry)) return []

        var sections = _pageSections(entry)
        var matches = []
        for (var i = 0; i < sections.length; i++) {
            if (!sections[i].visible) continue
            for (var j = 0; j < sections[i].searchTerms.length; j++) {
                if (sections[i].searchTerms[j].indexOf(query) !== -1) {
                    matches.push(sections[i].index)
                    break
                }
            }
        }
        return matches
    }

    // Does this page have any search matches? (or is search empty = show all)
    function _pageMatchesSearch(pageIndex) {
        if (_searchQuery.trim() === "") return true
        return _matchingSections(pageIndex).length > 0
    }

    // The sections to point out on a page opened from a search: none when all of them match, as for the page's name
    function _searchTargets(pageIndex) {
        const matches = _matchingSections(pageIndex)
        const available = _pageSections(settingsPagesModel.get(pageIndex)).filter(section => section.visible)
        return matches.length < available.length ? matches : []
    }

    function _navigateTo(pageIndex, sectionIndices = []) {
        const entry = settingsPagesModel.get(pageIndex)
        if (!_pageAvailable(entry)) {
            return
        }

        if (_selectedPageIndex !== pageIndex) {
            _selectedPageIndex = pageIndex
            rightPanel.source = entry.url
        }

        // Hand-written pages can have another root item
        if (rightPanel.item && typeof rightPanel.item.showGroups === "function") {
            rightPanel.item.showGroups(sectionIndices)
        }
    }

    function _navigateToFirstAvailablePage() {
        for (var i = 0; i < settingsPagesModel.count; i++) {
            if (_pageAvailable(settingsPagesModel.get(i))) {
                _navigateTo(i)
                return
            }
        }

        _selectedPageIndex = -1
        rightPanel.source = ""
    }

    // settingsPage is the untranslated page name from SettingsPages.json; settingsSection, when given, is the
    // untranslated name of one of its sections
    function showSettingsPage(settingsPage, settingsSection = "") {
        for (var i = 0; i < settingsPagesModel.count; i++) {
            var entry = settingsPagesModel.get(i)
            if (entry && entry.nameKey === settingsPage) {
                const section = _pageSections(entry).find(pageSection => pageSection.visible && pageSection.nameKey === settingsSection)
                _navigateTo(i, section ? [section.index] : [])
                break
            }
        }
    }

    // This need to block click event leakage to underlying map.
    DeadMouseArea {
        anchors.fill: parent
    }

    QGCPalette { id: qgcPal }

    Component.onCompleted: {
        if (_selectedPageIndex === -1) {
            _navigateToFirstAvailablePage()
        }
    }

    SettingsPagesModel { id: settingsPagesModel }

    Rectangle {
        anchors.fill:       leftPanel
        anchors.margins:    -_horizontalMargin * 2
        color:              qgcPal.windowPanel
        border.color:       qgcPal.borderSubtle
        radius:             ScreenTools.defaultBorderRadius
    }

    ColumnLayout {
        id:                 leftPanel
        width:              Math.max(buttonColumn.implicitWidth, _fullListWidth, ScreenTools.isMobile ? 0 : ScreenTools.defaultFontPixelWidth * 22)
        anchors.topMargin:  _verticalMargin * 1.5
        anchors.bottomMargin: _verticalMargin * 1.5
        anchors.top:        parent.top
        anchors.bottom:     parent.bottom
        anchors.leftMargin: _horizontalMargin * 3
        anchors.left:       parent.left
        spacing:            _verticalMargin / 2

        QGCTextField {
            id:                 searchField
            objectName:         "settings_searchField"
            Layout.fillWidth:   true
            placeholderText:    qsTr("Search settings...")

            onTextChanged: {
                settingsView._searchQuery = text
            }
        }

        QGCFlickable {
            id:                 buttonList
            objectName:         "settings_buttonList"
            Layout.fillWidth:   true
            Layout.fillHeight:  true
            contentHeight:      buttonColumn.height + _verticalMargin
            flickableDirection:  Flickable.VerticalFlick
            clip:               true

        ColumnLayout {
            id:         buttonColumn
            width:      buttonList.width
            spacing:    0

            Repeater {
                id:     buttonRepeater
                model:  settingsPagesModel

                ColumnLayout {
                    spacing: 0
                    Layout.fillWidth: true

                    required property int index
                    required property var model

                    property string pageName:    model.name ?? ""
                    property string pageIconUrl: model.iconUrl ?? ""
                    property string heading:     model.heading ?? ""
                    property bool pageAvailable: settingsView._pageAvailable(model)
                    property bool isSelected: settingsView._selectedPageIndex === index

                    onPageAvailableChanged: {
                        if (isSelected && !pageAvailable) {
                            settingsView._navigateToFirstAvailablePage()
                        }
                    }

                    visible: pageName === "Divider" ? settingsView._dividerVisible(index, heading)
                                                    : pageAvailable && settingsView._pageMatchesSearch(index)

                    SidebarDivider {
                        objectName: pageName === "Divider" && heading === "" ? "settingsDivider" : ""
                        visible: pageName === "Divider" && heading === ""
                    }

                    SidebarHeading {
                        objectName: heading === "" ? "" : "settingsHeading_" + model.headingKey
                        text: heading
                        visible: heading !== ""
                    }

                    // Page button
                    SettingsButton {
                        Layout.fillWidth: true
                        objectName:    "settingsButton_" + (model.nameKey ?? pageName)
                        text:          pageName
                        icon.source:   pageIconUrl
                        checked:       isSelected
                        visible:       pageName !== "Divider"

                        onClicked: {
                            if (mainWindow.allowViewSwitch()) {
                                settingsView._navigateTo(index, settingsView._searchTargets(index))
                            }
                        }
                    }
                }
            }
        }
    }
    }

    //-- Panel Contents
    Loader {
        id:                     rightPanel
        objectName:             "settings_rightPanel"
        anchors.leftMargin:     _horizontalMargin * 4
        anchors.rightMargin:    _horizontalMargin
        anchors.topMargin:      _verticalMargin
        anchors.bottomMargin:   _verticalMargin
        anchors.left:           leftPanel.right
        anchors.right:          parent.right
        anchors.top:            parent.top
        anchors.bottom:         parent.bottom
    }
}
