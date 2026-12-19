import QtQuick

Rectangle {
    property string label
    width: 120
    height: 48
    radius: 6
    color: Theme.accent

    Image {
        id: dot
        // QML ファイルからの相対パス。実体はリソース(qrc)の中を指す
        source: "../images/dot.svg"
        anchors.verticalCenter: parent.verticalCenter
        x: 6
    }

    Text {
        anchors.centerIn: parent
        text: parent.label
    }

    Component.onCompleted: console.log("B: dot=" + Qt.resolvedUrl(dot.source))
}
