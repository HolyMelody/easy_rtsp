import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

Rectangle {
    id: root
    color: "#0d0d1a"

    property var sdpContent: ""

    ColumnLayout {
        anchors.fill: parent
        spacing: 8
        anchors.margins: 8

        Text {
            text: "SDP 翻译"
            color: "white"
            font.pixelSize: 14
            font.bold: true
        }

        ScrollView {
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true

            TextArea {
                text: sdpContent || "暂无 SDP 内容"
                color: "white"
                font.pixelSize: 11
                font.family: "Courier New"
                readOnly: true
                wrapMode: TextArea.Wrap
                background: Rectangle {
                    color: "#16162a"
                    radius: 4
                }
            }
        }
    }
}
