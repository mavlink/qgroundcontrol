.pragma library

function format(seconds) {
    if (seconds < 60) {
        return qsTr("%1s").arg(seconds)
    }
    const minutes = Math.floor(seconds / 60)
    const remainder = String(seconds % 60).padStart(2, "0")
    if (minutes < 60) {
        return qsTr("%1m %2s").arg(minutes).arg(remainder)
    }
    return qsTr("%1h %2m %3s").arg(Math.floor(minutes / 60)).arg(String(minutes % 60).padStart(2, "0")).arg(remainder)
}
