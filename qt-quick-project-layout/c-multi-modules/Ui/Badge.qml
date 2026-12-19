import QtQuick

Rectangle {
    property alias text: label.text
    width: 120
    height: 48
    radius: 6
    color: "tomato"

    Text {
        id: label
        anchors.centerIn: parent
    }
}
