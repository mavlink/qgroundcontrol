import QtQuick
import QtTest

import "../../../../src/AutoPilotPlugins/APM/APMSerialBaud.js" as SerialBaud

/// Tests the SERIALn_BAUD choices behind the ArduPilot Ports page.
TestCase {
    name: "APMSerialBaudTest"

    // A subset of the ArduPilot metadata, in its order
    readonly property var _strings: ["1200", "111100", "115200", "12.5MBaud", "57600", "921600"]
    readonly property var _values: [1, 111, 115, 12500000, 57, 921]

    function _selected(choices, rawValue) {
        return choices.find(choice => choice.value === rawValue)
    }

    function test_baudRate_data() {
        return [
            { tag: "code", value: 115, rate: 115200 },
            { tag: "unset", value: 0, rate: 57600 },
            { tag: "kbaud", value: 3, rate: 3000 },
            { tag: "highestCode", value: 2000, rate: 2000000 },
            { tag: "exact", value: 115200, rate: 115200 },
            { tag: "exactUnlisted", value: 250000, rate: 250000 }
        ]
    }

    function test_baudRate(data) {
        compare(SerialBaud.baudRate(data.value), data.rate)
    }

    function test_codeKeepsItsChoices() {
        const choices = SerialBaud.baudChoices(_strings, _values, 57)
        compare(choices.map(choice => choice.value), _values)
        compare(_selected(choices, 57).label, "57600")
    }

    // The vehicle holds 115200 itself, and Fact has appended its "Unknown" entry for it
    function test_exactRateShowsAsItsListedChoice() {
        const choices = SerialBaud.baudChoices(_strings.concat(["Unknown: 115200"]), _values.concat([115200]), 115200)
        compare(choices.length, _values.length)
        compare(_selected(choices, 115200).label, "115200")
        verify(!choices.some(choice => choice.value === 115))
        verify(!SerialBaud.isUnlistedDirectBaud(_values, 115200))
    }

    function test_unlistedExactRateShowsAsItsNumber() {
        const choices = SerialBaud.baudChoices(_strings.concat(["Unknown: 250000"]), _values.concat([250000]), 250000)
        compare(choices.length, _values.length + 1)
        compare(_selected(choices, 250000).label, "250000")
        verify(SerialBaud.isUnlistedDirectBaud(_values, 250000))
    }

    function test_unlistedExactRateWithoutUnknownEntry() {
        const choices = SerialBaud.baudChoices(_strings, _values, 250000)
        compare(_selected(choices, 250000).label, "250000")
    }

    function test_listedExactValueKeepsItsLabel() {
        const choices = SerialBaud.baudChoices(_strings, _values, 12500000)
        compare(_selected(choices, 12500000).label, "12.5MBaud")
    }
}
