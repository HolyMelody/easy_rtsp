import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import QtWebEngine 1.10

Rectangle {
    id: root
    color: "#1A1A1C"  // Midnight Slate 2.0 per manifest

    property var sequenceData: ""

    ColumnLayout {
        anchors.fill: parent
        spacing: 8
        anchors.margins: 8

        Text {
            text: "RTSP 时序图 (WebEngine)"
            color: "#0F6CBD"  // Technology Blue per manifest
            font.pixelSize: 14
            font.bold: true
            font.family: "Segoe UI Light"
        }

        WebEngineView {
            id: webEngineView
            Layout.fillWidth: true
            Layout.fillHeight: true

            property bool isLoaded: false

            onLoadingChanged: {
                if (loadRequest.status === WebEngineView.LoadSucceededStatus) {
                    isLoaded = true;
                    if (root.sequenceData !== "") {
                        updateDiagram();
                    }
                }
            }

            function updateDiagram() {
                if (isLoaded) {
                    var html = generateMermaidHtml(root.sequenceData);
                    loadHtml(html);
                }
            }

            Component.onCompleted: {
                loadHtml(generateMermaidHtml(root.sequenceData || "sequenceDiagram\n    participant Client\n    participant Server\n    Note over Client,Server: 等待捕获信令..."))
            }
        }

        Connections {
            target: root
            function onSequenceDataChanged() {
                webEngineView.updateDiagram()
            }
        }
    }
    
    function generateMermaidScript(mermaidCode) {
        return "sequenceDiagram\n    participant Client\n    participant Server\n" + (mermaidCode || "\n    Note over Client,Server: 等待捕获信令...")
    }
    
    function generateMermaidHtml(mermaidCode) {
        return `
<!DOCTYPE html>
<html>
<head>
    <script src="https://cdn.jsdelivr.net/npm/mermaid/dist/mermaid.min.js"></script>
    <script>
        mermaid.initialize({ startOnLoad: true, theme: 'dark', securityLevel: 'loose' });
    </script>
    <style>
        body { background-color: #1A1A1C; margin: 0; padding: 20px; font-family: 'Segoe UI Light', sans-serif; }
        #diagram { width: 100%; }
    </style>
</head>
<body>
    <div id="diagram" class="mermaid">
        ${mermaidCode || "sequenceDiagram\n    participant Client\n    participant Server\n    Note over Client,Server: 等待捕获信令..."}
    </div>
</body>
</html>
        `
    }
}
