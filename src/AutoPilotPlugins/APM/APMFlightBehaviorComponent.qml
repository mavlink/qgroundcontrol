import QtQuick

import "APMFlightBehaviorRows.js" as FlightBehaviorRows

APMConfigRowsPage {
    objectNamePrefix: "flightBehavior"
    rowDefinitions: FlightBehaviorRows.flightBehaviorRows()
    showFilter: false
}
