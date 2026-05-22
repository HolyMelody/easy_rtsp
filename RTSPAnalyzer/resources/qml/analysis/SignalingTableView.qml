import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: root
    color: "#0d0d1a"

    property var signalingModel: null

    ColumnLayout {
        anchors.fill: parent
        spacing: 8
        anchors.margins: 8

        Text {
            text: "信号交互记录"
            color: "white"
            font.pixelSize: 14
            font.bold: true
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            ListView {
                model: signalingModel
                spacing: 2

                delegate: Rectangle {
                    width: ListView.view.width
                    height: 40
                    color: index % 2 === 0 ? "#16162a" : "#0d0d1a"

                    RowLayout {
                        anchors.fill: parent
                        anchors.margins: 8
                        spacing: 12

                        Text {
                            Layout.preferredWidth: 120
                            text: timestamp
                            color: "#666666"
                            font.pixelSize: 11
                        }

                        Text {
                            Layout.preferredWidth: 80
                            text: direction
                            color: direction === "发送" ? "#4CAF50" : "#2196F3"
                            font.pixelSize: 11
                        }

                        Text {
                            Layout.preferredWidth: 100
                            text: messageType
                            color: "#FFA726"
                            font.pixelSize: 11
                        }

                        Text {
                            Layout.fillWidth: true
                            text: content
                            color: "white"
                            font.pixelSize: 11
                            elide: Text.ElideRight
                        }
                    }
                }
            }
        }
    }
}
