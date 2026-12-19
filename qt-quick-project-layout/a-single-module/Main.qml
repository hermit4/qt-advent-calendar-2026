import QtQuick

Window {
    width: 240
    height: 120
    visible: true
    title: qsTr("A: single module")

    Card {
        id: card
        anchors.centerIn: parent
        label: "hello"
    }

    Component.onCompleted: console.log("A: Main loaded, Card.label=" + card.label)
}
