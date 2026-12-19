import QtQuick

Window {
    width: 240
    height: 120
    visible: true
    title: qsTr("B2: src / qml / assets")

    // pages/HomePage.qml は、追加の import なしで使える(QTP0004)
    HomePage {
        anchors.fill: parent
    }
}
