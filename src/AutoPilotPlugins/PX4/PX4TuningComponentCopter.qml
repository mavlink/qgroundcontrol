import QtQuick

import QGroundControl
import QGroundControl.Controls

SetupPage {
    id:             tuningPage
    pageComponent:  pageComponent

    Component {
        id: pageComponent

        PX4TuningComponentCopterAll {
        }
    } // Component - pageComponent
} // SetupPage
