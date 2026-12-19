import QtQuick

Window {
    width: 240
    height: 120
    visible: true
    title: qsTr("B: subdirs")

    // components/Card.qml と style/Theme.qml は、追加の import なしで使える(QTP0004)
    Card {
        anchors.centerIn: parent
        label: "hello"
    }

    Component.onCompleted: console.log("B: Theme.accent=" + Theme.accent)
}
