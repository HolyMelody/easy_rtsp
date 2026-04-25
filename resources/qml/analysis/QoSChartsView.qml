import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import QtCharts 2.15

Rectangle {
    id: root
    color: "#0d0d1a"

    property var qosData: null

    ColumnLayout {
        anchors.fill: parent
        spacing: 16
        anchors.margins: 16

        Text {
            text: "QoS 指标"
            color: "white"
            font.pixelSize: 14
            font.bold: true
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 16

            // Packet Loss Chart
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: "#16162a"
                radius: 4

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 8

                    Text {
                        text: "丢包率: " + (qosData ? qosData.packetLoss.toFixed(2) + "%" : "0%")
                        color: "white"
                        font.pixelSize: 12
                    }

                    ProgressBar {
                        Layout.fillWidth: true
                        value: qosData ? qosData.packetLoss : 0
                        from: 0
                        to: 100
                    }
                }
            }

            // Jitter Chart
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: "#16162a"
                radius: 4

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 8

                    Text {
                        text: "抖动: " + (qosData ? qosData.jitter.toFixed(2) + "ms" : "0ms")
                        color: "white"
                        font.pixelSize: 12
                    }

                    ProgressBar {
                        Layout.fillWidth: true
                        value: qosData ? qosData.jitter : 0
                        from: 0
                        to: 100
                    }
                }
            }
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 16

            // Bitrate Chart
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: "#16162a"
                radius: 4

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 8

                    Text {
                        text: "码率: " + (qosData ? qosData.bitrate.toFixed(2) + "kbps" : "0kbps")
                        color: "white"
                        font.pixelSize: 12
                    }

                    ProgressBar {
                        Layout.fillWidth: true
                        value: qosData ? qosData.bitrate : 0
                        from: 0
                        to: 10000
                    }
                }
            }

            // RTT Chart
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: "#16162a"
                radius: 4

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 8
                    spacing: 8

                    Text {
                        text: "往返时延: " + (qosData ? qosData.rtt + "ms" : "0ms")
                        color: "white"
                        font.pixelSize: 12
                    }

                    ProgressBar {
                        Layout.fillWidth: true
                        value: qosData ? qosData.rtt : 0
                        from: 0
                        to: 1000
                    }
                }
            }
        }
    }
}
