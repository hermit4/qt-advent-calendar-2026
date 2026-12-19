import QtQuick
import Core

Window {
    width: 240
    height: 120
    visible: true
    title: qsTr("C: multi modules")

    Counter { id: counter }

    Badge {
        anchors.centerIn: parent
        text: "count: " + counter.value
    }

    Component.onCompleted: console.log("C: Counter.value=" + counter.value)
}
