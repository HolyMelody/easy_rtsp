# RTSP Analyzer 架构重塑与大一统路线图 (v4.0 — AI可执行版)

## 1. 核心需求清单 (User Objectives)
- [x] **崩溃根治**: 解决流切换与重复点击引发的信号重入崩溃。
- [x] **噪声过滤**: 彻底清除 Payload 中的硬件标识噪声 (EA/AA:8A)。
- [ ] **数据聚合**: 实现信令、码流、网络 QoS、专家包的"大一统"存储。
- [ ] **全量导出**:
    - 导出 AI 分析所需的结构化 JSON。
    - 导出 IPC 团队调试所需的 NALU 关键帧 (SPS/PPS/IDR) 原始载荷。
    - 生成给人看的全案诊断报告 (Markdown)。

## 2. 当前项目现状 (Current Baseline)
- **JSON 防御引擎 V3.2**: 碎纸机级容错，支持深度截断数据的自动补全与万能闭合。
- **载荷提取引擎 V3.1**: 物理比率校验与硬件黑名单，确保 Hex 视图 100% 纯净。
- **物理重置逻辑**: 通过 `RESET_CAPTURE` 指令与 500ms 物理延迟，解决了重连稳定性。

### 2.1 现有代码资产盘点

| 组件 | 文件 | 数据持有方式 |
|------|------|-------------|
| `RTSPAnalyzerThread` | `src/analysis/RTSPAnalyzerThread.h/.cpp` | 内部持有 `m_session`, `m_signalingRecords`, `m_sdpInfo`, `m_rtpStats`, `m_anomalies`, `m_naluRecords`, `m_gopMetrics` |
| `RTSPAnalysisPage` | `src/ui/qt/RTSPAnalysisPage.h/.cpp` | UI层持有 `m_qosSamples`, `m_gopHistory`, `m_naluPendingQueue` 等；通过 `m_analyzer->getXxx()` 间接访问 |
| `PacketIndexManager` | `src/analysis/PacketIndexManager.h/.cpp` | Probe 报文索引，`ExpertTableModel` 底层 |
| `ReportExporterJson` | `src/analysis/ReportExporterJson.h/.cpp` | 参数化导出，不含 NALU/码流关联 |
| `ReportExporterMd` | `src/analysis/ReportExporterMd.h/.cpp` | 完整报告，含 NALU Timeline |
| `NALUParser` | `src/analysis/NALUParser.h/.cpp` | `NALUInfo` 无 Payload 字段 |

### 2.2 当前数据流 (问题所在)

```
RTSPAnalyzerThread ──signal──> RTSPAnalysisPage (UI层直接存储数据)
     │                              │
     │ m_signalingRecords           │ m_qosSamples (UI层采集)
     │ m_sdpInfo                    │ m_gopHistory (UI层采集)
     │ m_rtpStats                   │ m_naluPendingQueue
     │                              │
     └── getXxx() ──────────────> 导出函数 (从两个来源拼凑数据)

ProbeClient ──signal──> RTSPAnalysisPage
     │                     │
     │ PacketSummary       │ m_packetManager (Probe数据，与Analyzer数据无关联)
```

**核心问题**: 数据分散在 `RTSPAnalyzerThread` + `RTSPAnalysisPage` 两处，导出时拼凑；Probe 数据与 Analyzer 数据无关联索引。

## 3. 目标架构：Data Hub Architecture

### 3.1 目标数据流 (后端驱动模式)

**核心原则**: **数据来源必须唯一**。所有业务计算（QoS采样、GOP分析、协议统计、环境状态）全部下沉至后端，UI 仅作为数据的镜像展示。

```
RTSPAnalyzerThread ──signal──> AnalysisSessionManager (后端单向驱动)
     │                              │
ProbeClient ──signal───────────────>│ (汇聚所有协议发现)
     │                              │
EnvironmentChecker ──signal────────>│ (TShark/Npcap/网卡状态检测)
     │                              │
VideoRenderWidget ──signal─────────>│ (帧率/PTS实时计算)
     │                              │
     │                              ├── StreamDiagnosticSession (大一统结构体)
     │                              │
     │                              └──> RTSPAnalysisPage (纯UI转发，不自持数据)
     │                              └──> ReportExporterV4 (基于Session的离线导出)
```

### 3.2 [门面担当] 环境诊断中心 (Environmental Diagnosis) 规格

**地位**: 移动至 Tab 索引 0（首屏展示），替代原序列图位置，作为系统“仪表盘”。

- **网卡管理 (NIC Manager)**: 
  - 支持**手动切换网卡**，UI 实时显示各网卡的 PPS (Packets Per Second) 走势。
  - 自动识别活跃网卡并标记推荐。
- **环境健康检测 (System Health)**:
  - 采用现代化卡片式 UI，监控 TShark、Npcap 驱动、Probe Service 的连通性。
- **协议分布 (Protocol Distribution)**:
  - 优化后的 `ProtocolPieWidget`：饼图固定，图例部分包裹在 `QScrollArea` 中，支持 40+ 协议动态扩展及上下滚动。

### 3.3 `AnalysisSessionManager` — 类接口规格

**新建文件**: `src/analysis/AnalysisSessionManager.h`, `src/analysis/AnalysisSessionManager.cpp`
**父类**: `QObject`
**生命周期**: 由 `RTSPAnalysisPage` 持有

```cpp
namespace nccs {

class AnalysisSessionManager : public QObject
{
    Q_OBJECT

public:
    explicit AnalysisSessionManager(QObject* parent = nullptr);

    // === 数据写入 (后端信号驱动) ===
    void appendSignalingRecord(const SignalingRecord& record);
    void updateSDPInfo(const SDPInfo& sdpInfo);
    void appendQoSSample(const RTPStats& stats);
    void appendNALURecord(const NALUInfo& info);
    void updateGopMetrics(const GOPMetrics& metrics);
    void appendAnomaly(const Anomaly& anomaly);
    void trackNewProtocol(const QString& protocol);
    void updateEnvironmentStatus(const EnvironmentStatus& status); // 新增环境状态写入

    // === 数据读取 ===
    const StreamDiagnosticSession& session() const;
    void reset();   

signals:
    void sessionDataChanged(); 
    void signalingRecordAppended(const SignalingRecord& record);
    void protocolPoolUpdated(const QSet<QString>& allProtocols);
    void environmentStatusChanged(const EnvironmentStatus& status); // 新增环境状态信号
};

} // namespace nccs
```

### 3.4 `StreamDiagnosticSession` — 动态协议兼容模型

**新建文件**: `src/analysis/StreamDiagnosticSession.h`

```cpp
namespace nccs {

struct StreamDiagnosticSession
{
    // ... 现有信令/传输/码流域 ...

    // === 环境域 (V4.0 新增) ===
    EnvironmentStatus        envStatus;            // 记录 TShark/Npcap/NIC 状态
    QString                  selectedInterface;    // 当前选中的网卡名称

    // === 协议动态池 ===
    QSet<QString>            discoveredProtocols;  
    QMap<QString, uint64_t>  protocolPacketCounts; 

    // === 关联域 ===
    QMap<uint64_t, QByteArray> idrPayloadSamples; 

    void reset() {
        // ... 清空 Vector/Map ...
        envStatus = EnvironmentStatus();
        discoveredProtocols.clear();
        protocolPacketCounts.clear();
    }
};

} // namespace nccs
```

## 4. 待办事项与执行规格 (Next Steps & Execution Specs)

### 4.1 [Core] 基础设施：后端化数据中枢
- **实现 `AnalysisSessionManager`**: 承接所有容器，实现环境状态与协议池的同步。
- **集成 `EnvironmentChecker`**: 自动扫描系统依赖，检测 TShark/Npcap 存效性。

### 4.2 [Feature] 门面重塑：环境诊断首页
- **Tab 顺序调整**: 将原“探针联动”页重塑为“环境诊断”并移至首位。
- **NIC 管理交互**: 实现网卡手动选择列表，并集成 PPS 实时监控（利用 `IPHlpApi`）。
- **饼图滚动优化**: 升级 `ProtocolPieWidget` 布局，确保多协议下的 UI 鲁棒性。

### 4.3 [Refactor] RTSPAnalysisPage 镜像化重构
- **删除 UI 变量**: 彻底移除 UI 类中冗余的 `QVector` 和统计变量。
- **双向联动**: 确保 UI 切换网卡的操作能够实时反馈给后端分析引擎。

### 4.4 [Export] V4.0 大一统导出引擎
- **全要素打包**: 导出文件需包含环境配置快照、协议分布云图及 IDR 帧 256 字节载荷。

---
*此文档用于跨会话上下文传递。启动新对话时，请读取此文件以同步最新架构构想。*


