import QtQuick

Rectangle {
    property string label
    width: 120
    height: 48
    radius: 6
    color: Theme.accent

    Image {
        id: dot
        // QML ファイル(qml/components/)からの相対パス。実体はリソース(qrc)の中を指す
        source: "../../assets/images/dot.svg"
        anchors.verticalCenter: parent.verticalCenter
        x: 6
    }

    Text {
        anchors.centerIn: parent
        text: parent.label
    }

    Component.onCompleted: console.log("B2: dot=" + Qt.resolvedUrl(dot.source))
}
