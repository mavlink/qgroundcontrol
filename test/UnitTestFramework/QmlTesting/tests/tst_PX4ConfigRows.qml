import QtQuick
import QtTest

import "../../../../src/AutoPilotPlugins/Common/ConfigRows.js" as Rows

/// Tests the logic shared by the row-based PX4 setup pages.
TestCase {
    name: "ConfigRowsTest"

    // A delegate gets a copy of its row, not the object in the group
    function _copy(row) {
        return JSON.parse(JSON.stringify(row))
    }

    function test_hasShownRowAbove() {
        var rows = [{ id: "a" }, { id: "b" }, { id: "c" }]
        var shownIds = ["b", "c"]
        var shown = function(row) { return shownIds.indexOf(row.id) >= 0 }

        // The first shown row sits under the group heading's rule, so it needs none of its own
        verify(!Rows.hasShownRowAbove(rows, _copy(rows[0]), shown))
        verify(!Rows.hasShownRowAbove(rows, _copy(rows[1]), shown))
        verify(Rows.hasShownRowAbove(rows, _copy(rows[2]), shown))

        shownIds = ["a", "b", "c"]
        verify(!Rows.hasShownRowAbove(rows, _copy(rows[0]), shown))
        verify(Rows.hasShownRowAbove(rows, _copy(rows[1]), shown))
        verify(Rows.hasShownRowAbove(rows, _copy(rows[2]), shown))

        verify(!Rows.hasShownRowAbove(rows, { id: "missing" }, shown))
    }

    function test_bitSetCondition() {
        var row = { activeWhen: [{ param: "MASK", op: "bitSet", value: 1 }] }
        var rawValueOf = function(value) { return function(name) { return name === "MASK" ? value : undefined } }

        verify(Rows.isRowActive(row, rawValueOf(2)))
        verify(Rows.isRowActive(row, rawValueOf(7)))
        verify(!Rows.isRowActive(row, rawValueOf(5)))
        verify(!Rows.isRowActive(row, rawValueOf(0)))
    }
}
