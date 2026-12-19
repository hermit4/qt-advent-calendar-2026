import QtQuick

Item {
    // 同じモジュールの C++ の型(src/counter.h の Counter)と、components/ の Card
    Counter { id: counter }

    Card {
        anchors.centerIn: parent
        label: "count: " + counter.value
    }

    Component.onCompleted: {
        console.log("B2: Theme.accent=" + Theme.accent)
        console.log("B2: Counter.value=" + counter.value)
    }
}
