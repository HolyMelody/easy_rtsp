#pragma once

#include <QString>
#include <QVector>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include "common/Protocol.h"
#include "TSharkProcess.h"

namespace probe {

class HtmlReportGenerator {
public:
    struct StreamTask {
        protocol::ProbeSummary summary;
        QVector<nccs::TSharkPacket> recentPackets;
        QVector<nccs::ExpertAnomaly> anomalies;
        QString url;
        QString status;
        QVector<int> latencyDistribution;
    };

    static QString generate(const QVector<StreamTask>& tasks,
                           double cpuUsage = 0,
                           uint64_t memUsage = 0) {
        
        QJsonObject root;
        root["cpu"] = cpuUsage;
        root["mem"] = (double)memUsage;
        root["timestamp"] = QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss");
        
        QJsonArray tasksArray;
        for (const auto& task : tasks) {
            QJsonObject tObj;
            tObj["url"] = task.url;
            tObj["status"] = task.status;
            tObj["pps"] = task.summary.pps;
            tObj["bps"] = task.summary.bps;
            tObj["jitter"] = task.summary.jitter;
            tObj["loss"] = task.summary.loss_rate;
            
            QJsonArray latArray;
            for (int v : task.latencyDistribution) latArray.append(v);
            tObj["latency"] = latArray;
            
            QJsonArray anomaliesArray;
            for (const auto& a : task.anomalies) {
                QJsonObject aObj;
                aObj["level"] = a.level;
                aObj["title"] = a.title;
                aObj["suggestion"] = a.suggestion;
                anomaliesArray.append(aObj);
            }
            tObj["anomalies"] = anomaliesArray;
            
            QJsonArray pktsArray;
            int count = 0;
            for (auto it = task.recentPackets.rbegin(); it != task.recentPackets.rend() && count < 10; ++it, ++count) {
                QJsonObject pObj;
                pObj["no"] = it->frameNumber;
                pObj["time"] = it->relativeTime;
                pObj["proto"] = it->protocol;
                pObj["info"] = it->info.left(50);
                pktsArray.append(pObj);
            }
            tObj["packets"] = pktsArray;
            tasksArray.append(tObj);
        }
        root["tasks"] = tasksArray;
        
        QString jsonStr = QJsonDocument(root).toJson(QJsonDocument::Compact);

        QString html = R"(
<!DOCTYPE html>
<html lang="zh-CN">
<head>
    <meta charset="UTF-8">
    <title>RTSP-Analyzer 鍗忚瀹為獙瀹ゅ疄鏃舵姤鍛?/title>
    <style>
        body { font-family: 'Segoe UI', system-ui, sans-serif; background-color: #0f0f12; color: #e0e0e0; margin: 0; padding: 20px; line-height: 1.4; }
        .container { max-width: 1400px; margin: 0 auto; }
        .header { display: flex; justify-content: space-between; align-items: center; border-bottom: 2px solid #00f2ff; padding-bottom: 10px; margin-bottom: 20px; }
        .header h1 { color: #00f2ff; margin: 0; font-size: 24px; text-transform: uppercase; letter-spacing: 2px; }
        .sys-badge { padding: 5px 15px; border-radius: 4px; background: #1a1a24; border: 1px solid #333; font-size: 12px; font-family: monospace; }
        
        .task-grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(450px, 1fr)); gap: 20px; }
        .empty-state { grid-column: 1/-1; display: flex; flex-direction: column; align-items: center; justify-content: center; padding: 120px 20px; color: #444; text-align: center; perspective: 1000px; }
        .empty-icon { width: 100px; height: 100px; margin-bottom: 40px; background: radial-gradient(circle, rgba(0,242,255,0.08) 0%, rgba(0,0,0,0) 70%); border-radius: 50%; display: flex; align-items: center; justify-content: center; position: relative; border: 1px solid rgba(0,242,255,0.05); animation: floating 6s ease-in-out infinite; }
        @keyframes floating { 0%, 100% { transform: translateY(0); } 50% { transform: translateY(-10px); } }
        
        .empty-icon::after { content: ''; position: absolute; width: 100%; height: 100%; border-radius: 50%; border: 1px solid rgba(0,242,255,0.3); animation: sonar 4s infinite cubic-bezier(0.2, 0.8, 0.2, 1); opacity: 0; }
        @keyframes sonar { 0% { transform: scale(0.8); opacity: 0.6; } 100% { transform: scale(2.2); opacity: 0; } }
        
        .scan-container { width: 260px; height: 2px; background: rgba(255,255,255,0.02); border-radius: 10px; margin-top: 40px; position: relative; overflow: hidden; }
        .scan-bar { position: absolute; width: 150px; height: 100%; background: linear-gradient(90deg, transparent, rgba(0,242,255,0.8), transparent); filter: blur(2px); animation: slow-scan 3s infinite ease-in-out; }
        @keyframes slow-scan { 0% { left: -150px; opacity: 0; } 50% { opacity: 1; } 100% { left: 260px; opacity: 0; } }

        .empty-state h2 { color: #666; font-size: 18px; font-weight: 200; letter-spacing: 6px; text-transform: uppercase; margin: 0; text-shadow: 0 0 10px rgba(0,242,255,0.1); }
        .empty-state p { color: #333; font-size: 13px; margin-top: 15px; font-weight: 300; letter-spacing: 1px; }
        
        .task-card { background: #1a1a24; border-radius: 10px; padding: 20px; border: 1px solid #333; box-shadow: 0 4px 15px rgba(0,0,0,0.5); position: relative; }
        .task-header { display: flex; justify-content: space-between; align-items: center; margin-bottom: 15px; border-bottom: 1px solid #25252e; padding-bottom: 10px; }
        .task-url { color: #00f2ff; font-weight: bold; font-family: monospace; font-size: 13px; word-break: break-all; max-width: 80%; }
        
        .metrics-bar { display: grid; grid-template-columns: repeat(4, 1fr); gap: 10px; margin-bottom: 15px; }
        .metric-item { text-align: center; background: #0f0f12; padding: 8px; border-radius: 6px; }
        .metric-label { font-size: 9px; color: #888; text-transform: uppercase; margin-bottom: 2px; }
        .metric-value { font-size: 16px; font-weight: bold; color: #fff; }
        
        .topology-mini { height: 60px; background: #0f0f12; border-radius: 6px; margin-bottom: 15px; padding: 5px; }
        .topo-svg { width: 100%; height: 100%; }
        .topo-node { fill: #1a1a24; stroke: #00f2ff; stroke-width: 1; }
        .topo-text { fill: #fff; font-size: 10px; }
        .topo-link { stroke: #444; stroke-width: 1.5; stroke-dasharray: 4,4; animation: flow 2s linear infinite; }
        .topo-link.active { stroke: #34c759; }
        @keyframes flow { from { stroke-dashoffset: 20; } to { stroke-dashoffset: 0; } }

        .latency-chart { display: flex; align-items: flex-end; height: 50px; gap: 4px; margin-top: 5px; background: #0f0f12; padding: 10px 10px 20px 10px; border-radius: 6px; }
        .latency-bar { flex: 1; background: #00f2ff; min-height: 2px; transition: height 0.3s ease; position: relative; }
        .latency-bar::after { content: attr(data-label); position: absolute; bottom: -18px; left: 50%; transform: translateX(-50%); font-size: 8px; color: #555; }

        .expert-advice { margin-top: 15px; }
        .expert-box { background: #2a1a1a; border-left: 4px solid #ff4545; padding: 10px; margin-bottom: 8px; border-radius: 4px; font-size: 12px; }
        .expert-box.warning { background: #2a2a1a; border-left-color: #ffcc00; }
        .expert-box h5 { margin: 0 0 5px 0; color: #ff4545; }
        .expert-box.warning h5 { color: #ffcc00; }
        .expert-box p { margin: 0; color: #bbb; }
        
        .packet-table { width: 100%; border-collapse: collapse; font-size: 10px; margin-top: 10px; }
        .packet-table th { text-align: left; color: #555; padding: 4px; border-bottom: 1px solid #333; }
        .packet-table td { padding: 4px; border-bottom: 1px solid #25252e; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; max-width: 150px; }
        .proto-tag { padding: 1px 4px; border-radius: 2px; font-size: 9px; font-weight: bold; }
        .proto-rtp { background: #1a3a1a; color: #34c759; }
        
        .footer { margin-top: 30px; text-align: center; color: #444; font-size: 11px; }
    </style>
</head>
<body>
    <div class="container">
        <div class="header">
            <h1>Expert Protocol Lab</h1>
            <div class="sys-badge" id="sysMetrics">SYSTEM INITIALIZING...</div>
        </div>
        <div class="task-grid" id="taskGrid">
            <div style="grid-column: 1/-1; text-align: center; padding: 100px; color: #444; font-style: italic;">
                Awaiting connection from RTSP Hub...
            </div>
        </div>
        <div class="footer" id="lastUpdate">Expert Engine v2.0.0-evolution-A</div>
    </div>

    <script id="taskData" type="application/json">)" + jsonStr + R"(</script>

    <script>
        function renderUI(data) {
            if (!data) return;
            document.getElementById('sysMetrics').innerText = `CPU: ${data.cpu.toFixed(1)}% | MEM: ${(data.mem / 1024 / 1024).toFixed(1)} MB`;
            document.getElementById('lastUpdate').innerText = `LAST UPDATE: ${data.timestamp}`;
            const grid = document.getElementById('taskGrid');
            
            if (!data.tasks || data.tasks.length === 0) {
                // Avoid re-rendering if empty state is already correctly shown
                if (grid.querySelector('.empty-state')) return;

                grid.innerHTML = `
                <div class="empty-state">
                    <div class="empty-icon">
                        <svg width="40" height="40" viewBox="0 0 24 24" fill="none" stroke="#00f2ff" stroke-width="1" style="filter: drop-shadow(0 0 8px #00f2ff); opacity: 0.8;">
                            <path d="M12 2v4M12 18v4M4.93 4.93l2.83 2.83M16.24 16.24l2.83 2.83M2 12h4M18 12h4M4.93 19.07l2.83-2.83M16.24 7.76l2.83-2.83" />
                        </svg>
                    </div>
                    <h2>Engine Listening</h2>
                    <p>鍚庣鍒嗘瀽寮曟搸宸插氨缁紝姝ｅ湪闈欓粯鎵弿 RTSP 鍗忚鏍堜氦浜?..</p>
                    <div class="scan-container">
                        <div class="scan-bar"></div>
                    </div>
                </div>`;
                return;
            }

            let html = '';
            data.tasks.forEach(task => {
                const labels = ["<10", "20", "50", "100", "200", ">200"];
                const maxLat = Math.max(...task.latency, 1);
                
                html += `
                <div class="task-card">
                    <div class="task-header">
                        <div class="task-url">${task.url}</div>
                        <div style="font-size:10px; color:#34c759; font-weight:bold;">${task.status.toUpperCase()}</div>
                    </div>
                    <div class="metrics-bar">
                        <div class="metric-item"><div class="metric-label">PPS</div><div class="metric-value">${Math.floor(task.pps)}</div></div>
                        <div class="metric-item"><div class="metric-label">Mbps</div><div class="metric-value">${(task.bps/1000000).toFixed(2)}</div></div>
                        <div class="metric-item"><div class="metric-label">Jitter</div><div class="metric-value">${task.jitter.toFixed(1)}</div></div>
                        <div class="metric-item"><div class="metric-label">Loss</div><div class="metric-value">${task.loss.toFixed(2)}%</div></div>
                    </div>
                    <div class="topology-mini">
                        <svg class="topo-svg" viewBox="0 0 600 80">
                            <rect x="20" y="20" width="80" height="40" rx="5" class="topo-node" /><text x="60" y="45" text-anchor="middle" class="topo-text" dy=".3em">HUB</text>
                            <rect x="240" y="20" width="80" height="40" rx="5" class="topo-node" /><text x="280" y="45" text-anchor="middle" class="topo-text" dy=".3em">PROBE</text>
                            <rect x="460" y="20" width="80" height="40" rx="5" class="topo-node" /><text x="500" y="45" text-anchor="middle" class="topo-text" dy=".3em">SERVER</text>
                            <line x1="100" y1="40" x2="240" y2="40" class="topo-link active" />
                            <line x1="320" y1="40" x2="460" y2="40" class="topo-link ${task.pps > 0 ? 'active' : ''}" />
                        </svg>
                    </div>
                    <div style="font-size:9px; color:#555; margin-bottom:2px; text-transform:uppercase; font-weight:bold;">Latency Distribution (ms)</div>
                    <div class="latency-chart">
                        ${task.latency.map((v, i) => `<div class="latency-bar" style="height:${(v*100/maxLat)}%" data-label="${labels[i]}"></div>`).join('')}
                    </div>
                    <div class="expert-advice">
                        ${task.anomalies.map(a => `
                            <div class="expert-box ${a.level.toLowerCase()}">
                                <h5>${a.title}</h5>
                                <p>${a.suggestion}</p>
                            </div>
                        `).join('')}
                    </div>
                    <table class="packet-table">
                        <thead><tr><th>FRAME</th><th>OFFSET</th><th>PROTO</th><th>INFO</th></tr></thead>
                        <tbody>
                            ${task.packets.map(p => `
                                <tr>
                                    <td>#${p.no}</td>
                                    <td>${p.time.toFixed(3)}s</td>
                                    <td><span class="proto-tag proto-rtp">${p.proto}</span></td>
                                    <td title="${p.info}">${p.info}</td>
                                </tr>
                            `).join('')}
                        </tbody>
                    </table>
                </div>`;
            });
            grid.innerHTML = html;
        }

        async function update() {
            try {
                const resp = await fetch(window.location.href, { cache: 'no-store' });
                const text = await resp.text();
                const parser = new DOMParser();
                const doc = parser.parseFromString(text, 'text/html');
                const jsonEl = doc.getElementById('taskData');
                if (jsonEl) {
                    const data = JSON.parse(jsonEl.textContent);
                    // Check if tasks exist to prevent flashing the empty state
                    if (data.tasks && data.tasks.length > 0) {
                        renderUI(data);
                    } else {
                        // Only render empty state if it was already showing or if we really have no tasks
                        const grid = document.getElementById('taskGrid');
                        if (!grid.querySelector('.task-card')) {
                            renderUI(data);
                        }
                    }
                }
            } catch (e) {}
        }

        // Initial render
        try {
            const initialJson = document.getElementById('taskData').textContent;
            if (initialJson) renderUI(JSON.parse(initialJson));
        } catch(e) {}
        
        setInterval(update, 1000);
    </script>
</body>
</html>
)";
        return html;
    }
};

} // namespace probe
