import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Controls.Material 2.15
import QtQuick.Layouts 1.15
import NCCS 1.0
import "../analysis"

Rectangle {
    id: root
    color: "#0d0d1a"

    property var analysisController: null

    ColumnLayout {
        anchors.fill: parent
        spacing: 0

        // Toolbar
        Rectangle {
            Layout.fillWidth: true
            Layout.preferredHeight: 54
            color: "#1a1a2e"

            RowLayout {
                anchors.fill: parent
                anchors.margins: 10
                spacing: 12

                Text {
                    text: "RTSP Analysis"
                    color: "white"
                    font.pixelSize: 16
                    font.bold: true
                }

                Item { Layout.fillWidth: true }

                Text {
                    text: analysisController ? "Status: " + analysisController.status : "Status: Ready"
                    color: "#666666"
                    font.pixelSize: 12
                }

                Button {
                    text: analysisController && analysisController.isAnalyzing ? "Stop" : "Start Analysis"
                    Layout.preferredWidth: 120
                    Layout.preferredHeight: 36

                    background: Rectangle {
                        color: parent.hovered ? "#1E88E5" : "#0078D4"
                        radius: 4
                    }

                    contentItem: Text {
                        text: parent.text
                        color: "white"
                        horizontalAlignment: Text.AlignHCenter
                        verticalAlignment: Text.AlignVCenter
                        font.pixelSize: 12
                    }

                    onClicked: {
                        if (analysisController) {
                            if (analysisController.isAnalyzing) {
                                analysisController.stopAnalysis();
                            } else {
                                analysisController.startAnalysis();
                            }
                        }
                    }
                }
            }
        }

        // Tab bar
        TabBar {
            id: tabBar
            Layout.fillWidth: true
            Layout.preferredHeight: 40
            background: Rectangle {
                color: "#16162a"
            }

            TabButton {
                text: "Signaling"
                width: implicitWidth
                height: parent.height
                contentItem: Text {
                    text: parent.text
                    color: parent.checked ? "#0078D4" : "white"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: 12
                }
                background: Rectangle {
                    color: parent.checked ? "#1a1a2e" : "transparent"
                }
            }

            TabButton {
                text: "SDP"
                width: implicitWidth
                height: parent.height
                contentItem: Text {
                    text: parent.text
                    color: parent.checked ? "#0078D4" : "white"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: 12
                }
                background: Rectangle {
                    color: parent.checked ? "#1a1a2e" : "transparent"
                }
            }

            TabButton {
                text: "QoS"
                width: implicitWidth
                height: parent.height
                contentItem: Text {
                    text: parent.text
                    color: parent.checked ? "#0078D4" : "white"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: 12
                }
                background: Rectangle {
                    color: parent.checked ? "#1a1a2e" : "transparent"
                }
            }

            TabButton {
                text: "Score"
                width: implicitWidth
                height: parent.height
                contentItem: Text {
                    text: parent.text
                    color: parent.checked ? "#0078D4" : "white"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: 12
                }
                background: Rectangle {
                    color: parent.checked ? "#1a1a2e" : "transparent"
                }
            }

            TabButton {
                text: "Sequence"
                width: implicitWidth
                height: parent.height
                contentItem: Text {
                    text: parent.text
                    color: parent.checked ? "#0078D4" : "white"
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    font.pixelSize: 12
                }
                background: Rectangle {
                    color: parent.checked ? "#1a1a2e" : "transparent"
                }
            }
        }

        // Tab content
        StackLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            currentIndex: tabBar.currentIndex

            // Signaling Tab
            SignalingTableView {
                signalingModel: analysisController ? analysisController.signalingModel : null
            }

            // SDP Tab
            SDPTranslationView {
                sdpContent: analysisController ? analysisController.sdpContent : ""
            }

            // QoS Tab
            QoSChartsView {
                qosData: analysisController ? analysisController.qosData : null
            }

            // Score Tab
            ScoreDashboardView {
                scoreData: analysisController ? analysisController.scoreData : null
            }

            // Sequence Tab
            SequenceDiagramView {
                sequenceData: analysisController ? analysisController.sequenceData : ""
            }
        }
    }
}
