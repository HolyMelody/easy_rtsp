#pragma once

#include <QString>
#include <QVector>
#include <QDateTime>
#include "common/Protocol.h"
#include "TSharkProcess.h"

namespace probe {

class HtmlReportGenerator {
public:
    static QString generate(const protocol::ProbeSummary& summary, 
                           const QVector<nccs::TSharkPacket>& recentPackets,
                           const QString& status) {
        QString html = R"(
<!DOCTYPE html>
<html lang="zh-CN">
<head>
    <meta charset="UTF-8">
    <meta http-equiv="refresh" content="2">
    <title>RTSP-Analyzer 协议实验室实时报告</title>
    <style>
        body { font-family: 'Segoe UI', Tahoma, Geneva, Verdana, sans-serif; background-color: #0f0f12; color: #e0e0e0; margin: 0; padding: 20px; }
        .container { max-width: 1200px; margin: 0 auto; }
        .header { display: flex; justify-content: space-between; align-items: center; border-bottom: 2px solid #00f2ff; padding-bottom: 10px; margin-bottom: 20px; }
        .header h1 { color: #00f2ff; margin: 0; font-size: 24px; text-transform: uppercase; letter-spacing: 2px; }
        .status-badge { padding: 5px 15px; border-radius: 20px; font-weight: bold; font-size: 14px; background: #1a1a24; border: 1px solid #34c759; color: #34c759; }
        .dashboard { display: grid; grid-template-columns: repeat(auto-fit, minmax(250px, 1fr)); gap: 20px; margin-bottom: 30px; }
        .card { background: #1a1a24; border-radius: 10px; padding: 20px; border: 1px solid #333; box-shadow: 0 4px 15px rgba(0,0,0,0.5); }
        .card h3 { margin: 0 0 15px 0; color: #888; font-size: 14px; text-transform: uppercase; }
        .card .value { font-size: 32px; font-weight: bold; color: #fff; }
        .card .unit { font-size: 16px; color: #00f2ff; margin-left: 5px; }
        .packet-list { background: #1a1a24; border-radius: 10px; padding: 20px; border: 1px solid #333; }
        table { width: 100%; border-collapse: collapse; margin-top: 10px; }
        th { text-align: left; color: #888; font-size: 12px; text-transform: uppercase; padding: 10px; border-bottom: 1px solid #333; }
        td { padding: 12px 10px; font-size: 14px; border-bottom: 1px solid #25252e; }
        .proto-rtsp { color: #007AFF; font-weight: bold; }
        .proto-rtp { color: #34C759; }
        .proto-rtcp { color: #FF9500; }
        .footer { margin-top: 30px; text-align: center; color: #555; font-size: 12px; }
    </style>
</head>
<body>
    <div class="container">
        <div class="header">
            <h1>RTSP-Analyzer Protocol Lab</h1>
            <div class="status-badge">● )" + status + R"(</div>
        </div>

        <div class="dashboard">
            <div class="card">
                <h3>当前包速率</h3>
                <div class="value">)" + QString::number(summary.pps, 'f', 0) + R"(<span class="unit">PPS</span></div>
            </div>
            <div class="card">
                <h3>实时带宽</h3>
                <div class="value">)" + QString::number(summary.bps / 1000000.0, 'f', 2) + R"(<span class="unit">Mbps</span></div>
            </div>
            <div class="card">
                <h3>网络抖动</h3>
                <div class="value">)" + QString::number(summary.jitter, 'f', 1) + R"(<span class="unit">ms</span></div>
            </div>
            <div class="card">
                <h3>丢包率</h3>
                <div class="value">)" + QString::number(summary.loss_rate, 'f', 2) + R"(<span class="unit">%</span></div>
            </div>
        </div>

        <div class="packet-list">
            <h3>最近分析报文 (实时滚动)</h3>
            <table>
                <thead>
                    <tr>
                        <th>帧号</th>
                        <th>时间偏移</th>
                        <th>协议</th>
                        <th>概要信息</th>
                    </tr>
                </thead>
                <tbody>
)";
        
        for (int i = recentPackets.size() - 1; i >= 0; --i) {
            const auto& p = recentPackets[i];
            QString protoClass = "proto-other";
            if (p.protocol == "RTSP") protoClass = "proto-rtsp";
            else if (p.protocol == "RTP") protoClass = "proto-rtp";
            else if (p.protocol == "RTCP") protoClass = "proto-rtcp";

            html += "<tr>";
            html += "<td>" + QString::number(p.frameNumber) + "</td>";
            html += "<td>" + QString::number(p.relativeTime, 'f', 4) + "s</td>";
            html += "<td><span class=\"" + protoClass + "\">" + p.protocol + "</span></td>";
            html += "<td>" + p.info.toHtmlEscaped() + "</td>";
            html += "</tr>";
        }

        html += R"(
                </tbody>
            </table>
        </div>

        <div class="footer">
            最后更新时间: )" + QDateTime::currentDateTime().toString("yyyy-MM-dd hh:mm:ss") + R"( | RTSP-Analyzer Probe Engine v2.0
        </div>
    </div>
</body>
</html>
)";
        return html;
    }
};

} // namespace probe
