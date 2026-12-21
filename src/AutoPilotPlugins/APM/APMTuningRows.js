.pragma library

// Row definitions for APMTuningComponent.qml, in the ConfigRows.js schema plus the APMConfigRowsPage.qml fields.
// ArduPilot 4.7 renamed and rescaled PSC_ACCZ_P/I to PSC_D_ACC_P/I, so each has a cell with its own slider range.

function tuningRows() {
    return [
        {
            id: "rollPitch", group: qsTr("Flight Response"), title: qsTr("Roll/pitch sensitivity"),
            description: qsTr("Slide right if the copter is sluggish, left if it is twitchy. Sets the roll and pitch rate P and I gains together."),
            cells: [
                { param: "ATC_RAT_RLL_P", label: qsTr("Sensitivity"),
                  slider: { from: 0.08, to: 0.4, step: 0.02, decimals: 3 },
                  linked: [{ param: "ATC_RAT_RLL_I" }, { param: "ATC_RAT_PIT_P" }, { param: "ATC_RAT_PIT_I" }] }
            ]
        },
        {
            id: "climb", group: qsTr("Flight Response"), title: qsTr("Climb sensitivity"),
            description: qsTr("Slide right to climb more aggressively, left to climb more gently. Also sets the I gain to twice the P gain."),
            cells: [
                { param: "PSC_ACCZ_P", label: qsTr("Sensitivity"),
                  slider: { from: 0.03, to: 1.0, step: 0.05, decimals: 3 },
                  linked: [{ param: "PSC_ACCZ_I", scale: 2 }] },
                { param: "PSC_D_ACC_P", label: qsTr("Sensitivity"),
                  slider: { from: 0.003, to: 0.1, step: 0.005, decimals: 4 },
                  linked: [{ param: "PSC_D_ACC_I", scale: 2 }] }
            ]
        },
        {
            id: "rcFeel", group: qsTr("Flight Response"), title: qsTr("RC roll/pitch feel"),
            description: qsTr("Slide left for crisp control, right for soft control."),
            cells: [
                { param: "ATC_INPUT_TC", label: qsTr("Time constant"), slider: { from: 0, to: 1, step: 0.1, decimals: 2 } }
            ]
        },
        {
            id: "motorSpin", group: qsTr("Flight Response"), title: qsTr("Motor spin"),
            description: qsTr("Spin while armed shows the motors are armed and should be lower than minimum thrust."),
            cells: [
                { param: "MOT_SPIN_ARM", label: qsTr("Spin while armed"), slider: { from: 0, to: 0.3, step: 0.05, decimals: 2 } },
                { param: "MOT_SPIN_MIN", label: qsTr("Minimum thrust"), slider: { from: 0, to: 0.3, step: 0.05, decimals: 2 } }
            ]
        },

        {
            id: "autoTune", group: qsTr("AutoTune"), title: qsTr("AutoTune"),
            description: qsTr("Tunes the rate gains in flight while the AutoTune switch is on."),
            cells: [
                { param: "AUTOTUNE_AXES", label: qsTr("Axes") },
                { autoTuneSwitch: true, label: qsTr("Switch channel") },
                { param: "AUTOTUNE_AGGR", label: qsTr("Aggressiveness") },
                { param: "AUTOTUNE_MIN_D", label: qsTr("Min. D gain") }
            ]
        },

        {
            id: "inFlight", group: qsTr("In-Flight Tuning"), title: qsTr("Tuning knob"),
            description: qsTr("Adjusts one parameter in flight with a transmitter knob, between the min. and max. values."),
            activeWhen: [{ param: "TUNE", op: "ne", value: 0 }],
            cells: [
                { param: "TUNE", label: qsTr("Parameter") },
                { param: "TUNE_MIN", label: qsTr("Min."), showWhen: [{ param: "TUNE", op: "ne", value: 0 }] },
                { param: "TUNE_MAX", label: qsTr("Max"), showWhen: [{ param: "TUNE", op: "ne", value: 0 }] }
            ]
        }
    ]
}
