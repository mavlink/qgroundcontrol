import QtQuick

import QGroundControl
import QGroundControl.Controls

/// Picks the RC channel (7 to 12) whose switch starts AutoTune, by setting that channel's RCn_OPTION to AutoTune
QGCComboBox {
    id: root

    required property var controller

    readonly property int _firstOptionChannel:  7
    readonly property int _lastOptionChannel:   12
    readonly property int _autoTuneOption:      17

    property Fact _ch7Opt:  controller.getParameterFact(-1, "RC7_OPTION")
    property Fact _ch8Opt:  controller.getParameterFact(-1, "RC8_OPTION")
    property Fact _ch9Opt:  controller.getParameterFact(-1, "RC9_OPTION")
    property Fact _ch10Opt: controller.getParameterFact(-1, "RC10_OPTION")
    property Fact _ch11Opt: controller.getParameterFact(-1, "RC11_OPTION")
    property Fact _ch12Opt: controller.getParameterFact(-1, "RC12_OPTION")

    function calcAutoTuneChannel() {
        currentIndex = 0
        for (let channel = _firstOptionChannel; channel <= _lastOptionChannel; channel++) {
            if (controller.getParameterFact(-1, "RC" + channel + "_OPTION").value === _autoTuneOption) {
                currentIndex = channel - _firstOptionChannel + 1
                break
            }
        }
    }

    function setChannelAutoTuneOption(channel) {
        for (let optionChannel = _firstOptionChannel; optionChannel <= _lastOptionChannel; optionChannel++) {
            const optionFact = controller.getParameterFact(-1, "RC" + optionChannel + "_OPTION")
            if (optionFact.value === _autoTuneOption) {
                optionFact.value = 0
            }
        }
        if (channel !== 0) {
            controller.getParameterFact(-1, "RC" + channel + "_OPTION").value = _autoTuneOption
        }
    }

    sizeToContents: true
    model:          [qsTr("None"), qsTr("Channel 7"), qsTr("Channel 8"), qsTr("Channel 9"), qsTr("Channel 10"), qsTr("Channel 11"), qsTr("Channel 12")]

    onActivated: (index) => setChannelAutoTuneOption(index === 0 ? 0 : index + _firstOptionChannel - 1)

    Connections { target: root._ch7Opt;  function onValueChanged() { root.calcAutoTuneChannel() } }
    Connections { target: root._ch8Opt;  function onValueChanged() { root.calcAutoTuneChannel() } }
    Connections { target: root._ch9Opt;  function onValueChanged() { root.calcAutoTuneChannel() } }
    Connections { target: root._ch10Opt; function onValueChanged() { root.calcAutoTuneChannel() } }
    Connections { target: root._ch11Opt; function onValueChanged() { root.calcAutoTuneChannel() } }
    Connections { target: root._ch12Opt; function onValueChanged() { root.calcAutoTuneChannel() } }

    Component.onCompleted: calcAutoTuneChannel()
}
