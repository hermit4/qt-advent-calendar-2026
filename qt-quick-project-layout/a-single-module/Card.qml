import QtQuick

Rectangle {
    property string label
    width: 120
    height: 48
    radius: 6
    color: "tomato"

    Text {
        anchors.centerIn: parent
        text: parent.label
    }
}
