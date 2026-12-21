.pragma library

// SERIALn_BAUD choices for the Ports page. The metadata lists short codes (115 is 115200 baud), but ArduPilot also
// takes a value over 2000 as the exact baud rate, so a vehicle can hold 115200 itself. Mirrors
// AP_SerialManager::map_baudrate.

var _directBaudMin = 2001

var _codeBauds = {
    1: 1200, 2: 2400, 4: 4800, 9: 9600, 19: 19200, 38: 38400, 57: 57600, 100: 100000, 111: 111100,
    115: 115200, 230: 230400, 256: 256000, 460: 460800, 500: 500000, 921: 921600, 1500: 1500000, 2000: 2000000
}

/// The baud rate ArduPilot uses for a SERIALn_BAUD value
function baudRate(value) {
    var rate = Number(value)
    if (rate <= 0) {
        rate = 57
    }
    if (_codeBauds[rate] !== undefined) {
        return _codeBauds[rate]
    }
    return rate >= _directBaudMin ? rate : rate * 1000
}

/// True when the value is an exact baud rate rather than a short code
function isDirectBaud(value) {
    return Number(value) >= _directBaudMin && _codeBauds[Number(value)] === undefined
}

/// [{ label, value }] for ConfigChoiceComboBox, one per baud rate. When rawValue is an exact rate, the choice with that
/// rate takes rawValue as its value so it shows as selected; a rate the metadata does not list is added as its number.
/// strings and values are the Fact's enumStrings and enumValues, which may hold the "Unknown" entry Fact adds for a value
/// it does not list.
function baudChoices(strings, values, rawValue) {
    var currentRate = baudRate(rawValue)
    var choices = []
    var rates = []
    var hasCurrent = false

    for (var i = 0; i < values.length; i++) {
        var value = Number(values[i])
        var rate = baudRate(value)
        if (rates.indexOf(rate) >= 0) {
            continue
        }
        var label = strings[i]
        // Fact's "Unknown: <value>" entry, in any language, carries the value itself
        if (value === Number(rawValue) && isDirectBaud(value) && label.indexOf(String(value)) >= 0) {
            label = String(value)
        }
        if (rate === currentRate) {
            value = Number(rawValue)
            hasCurrent = true
        }
        rates.push(rate)
        choices.push({ "label": label, "value": value })
    }

    if (!hasCurrent && rawValue !== undefined) {
        choices.push({ "label": String(Number(rawValue)), "value": Number(rawValue) })
    }

    return choices
}

/// True when rawValue is an exact rate that no short code in values stands for, so the page explains it
function isUnlistedDirectBaud(values, rawValue) {
    if (!isDirectBaud(rawValue)) {
        return false
    }
    for (var i = 0; i < values.length; i++) {
        if (Number(values[i]) !== Number(rawValue) && baudRate(values[i]) === Number(rawValue)) {
            return false
        }
    }
    return true
}
