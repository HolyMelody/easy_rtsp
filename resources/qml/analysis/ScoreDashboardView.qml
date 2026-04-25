import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import QtQuick.Shapes 1.15

Rectangle {
    id: root
    color: "#1A1A1C"  // Midnight Slate 2.0 per manifest

    property var scoreData: null
    property real overallScore: scoreData ? scoreData.overallScore : 0

    ColumnLayout {
        anchors.fill: parent
        spacing: 16
        anchors.margins: 16

        Text {
            text: "QoS 评分仪表盘 (QtQuick.Shapes)"
            color: "#0F6CBD"  // Technology Blue per manifest
            font.pixelSize: 14
            font.bold: true
            font.family: "Segoe UI Light"
        }

        // Overall Score Gauge (Semi-circle gauge per manifest)
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 200
            color: "#16162a"
            radius: 8

            RowLayout {
                anchors.fill: parent
                anchors.margins: 16
                spacing: 20

                // Semi-circle gauge
                Item {
                    Layout.preferredWidth: 180
                    Layout.fillHeight: true

                    Shape {
                        id: gaugeBackground
                        anchors.centerIn: parent
                        width: 160
                        height: 80
                        
                        ShapePath {
                            fillColor: "transparent"
                            strokeColor: "#333333"
                            strokeWidth: 12
                            startX: 0
                            startY: 80
                            PathArc {
                                x: 160
                                y: 80
                                radiusX: 80
                                radiusY: 80
                                direction: PathArc.Clockwise
                            }
                        }
                    }

                    Shape {
                        id: gaugeFill
                        anchors.centerIn: parent
                        width: 160
                        height: 80
                        
                        ShapePath {
                            id: gaugePath
                            fillColor: "transparent"
                            strokeColor: overallScore >= 80 ? "#4CAF50" : (overallScore >= 60 ? "#FFA726" : "#F44336")
                            strokeWidth: 12
                            startX: 0
                            startY: 80
                            PathArc {
                                id: gaugeArc
                                x: 160 * (overallScore / 100)
                                y: 80
                                radiusX: 80
                                radiusY: 80
                                direction: PathArc.Clockwise
                            }
                        }
                        
                        // Animated transition for score changes (per manifest)
                        Behavior on strokeColor {
                            ColorAnimation { duration: 300 }
                        }
                    }

                    Text {
                        anchors.centerIn: parent
                        anchors.verticalCenterOffset: 20
                        text: overallScore.toFixed(1)
                        color: "white"
                        font.pixelSize: 32
                        font.bold: true
                        font.family: "Segoe UI Light"
                    }
                }

                // Score details
                ColumnLayout {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    spacing: 8

                    Text {
                        text: "总体评分"
                        color: "#666666"
                        font.pixelSize: 12
                        font.family: "Segoe UI Light"
                    }

                    Text {
                        text: overallScore >= 90 ? "优秀" : (overallScore >= 75 ? "良好" : (overallScore >= 60 ? "及格" : "需改进"))
                        color: overallScore >= 80 ? "#4CAF50" : (overallScore >= 60 ? "#FFA726" : "#F44336")
                        font.pixelSize: 24
                        font.bold: true
                        font.family: "Segoe UI Light"
                    }

                    Text {
                        text: scoreData ? `协议合规: ${scoreData.complianceScore}` : "协议合规: --"
                        color: "white"
                        font.pixelSize: 14
                        font.family: "Segoe UI Light"
                    }

                    Text {
                        text: scoreData ? `传输健康: ${scoreData.transportScore}` : "传输健康: --"
                        color: "white"
                        font.pixelSize: 14
                        font.family: "Segoe UI Light"
                    }
                }
            }
        }

        // Detailed scores
        RowLayout {
            Layout.fillWidth: true
            spacing: 16

            // Compliance Score with mini gauge
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: "#16162a"
                radius: 4

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8

                    Text {
                        text: "协议合规"
                        color: "#666666"
                        font.pixelSize: 12
                        font.family: "Segoe UI Light"
                    }

                    Text {
                        text: scoreData ? scoreData.complianceScore : "0"
                        color: "white"
                        font.pixelSize: 32
                        font.bold: true
                        font.family: "Segoe UI Light"
                    }
                }
            }

            // Transport Score with mini gauge
            Rectangle {
                Layout.fillWidth: true
                Layout.fillHeight: true
                color: "#16162a"
                radius: 4

                ColumnLayout {
                    anchors.fill: parent
                    anchors.margins: 12
                    spacing: 8

                    Text {
                        text: "传输健康"
                        color: "#666666"
                        font.pixelSize: 12
                        font.family: "Segoe UI Light"
                    }

                    Text {
                        text: scoreData ? scoreData.transportScore : "0"
                        color: "white"
                        font.pixelSize: 32
                        font.bold: true
                        font.family: "Segoe UI Light"
                    }
                }
            }
        }
    }
    
    // Animated transition for score changes (per manifest)
    Behavior on overallScore {
        NumberAnimation { duration: 500; easing.type: Easing.OutCubic }
    }
}
