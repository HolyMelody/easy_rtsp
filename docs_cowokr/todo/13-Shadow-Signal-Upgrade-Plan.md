# 影子信号升级为一级数据源 — RTP 层诊断改造计划

## 1. 渐进式实施路线图 (Roadmap)

### 阶段 1：数据模型定义 (基础夯实)
- **目标**：统一前后端数据语言，扩展 `PacketSummary` 结构体。
- **验证**：编译通过，数据结构能够承载 RTP/NALU 诊断字段。

### 阶段 2：影子诊断引擎升级 (逻辑核心)
- **目标**：在 `RTSPAnalyzerThread` 中实现自主实时诊断（Seq 间隙 + FU-A 状态机）。
- **验证**：日志输出正确的丢包数和帧完整性标记。

### 阶段 3：GOP Bar 定性可视化 (产品化展示)
- **目标**：引入绿/红/橙三色方案，让用户直观感知花屏风险。
- **验证**：模拟丢包时 GOP Bar 实时变色并显示警示三角。

### 阶段 4：全景矩阵与跨页联动 (专家级回溯)
- **目标**：提供万级报文像素矩阵，实现从“帧”到“包”的深度联动跳转。
- **验证**：点击播放页红块，矩阵页自动定位至异常 Seq 区间。

---

## 2. 核心方针
- **低风险推进**：采用“内核先行，UI跟进”的顺序，每步均可独立编译验证。
- **可追溯性**：建立“物理包状态 -> 逻辑帧健康 -> 视觉警示”的完整追溯链条。
- **去中心化**：降低对管理员权限和后端 Probe 的依赖，实现本地化秒级诊断。

---

## 3. 核心数据模型扩展 (Details)

必须在 `RTSPDataModels.h` 中扩展 `PacketSummary`，使其承载 RTP 层的诊断结果：

```cpp
struct PacketSummary {
    // --- 现有基础字段 ---
    uint64_t frameNumber;
    double timestamp;
    QString srcIp;
    QString dstIp;
    QString protocol; // "RTP", "UDP", "TCP"
    uint32_t length;
    QString info;

    // --- [新增] RTP 层诊断 ---
    uint16_t rtpSeq = 0;           // RTP 序列号
    bool     hasSeqGap = false;    // 是否存在序列号空隙
    uint16_t lossCount = 0;        // 丢失包数统计

    // --- [新增] NALU/帧完整性 ---
    uint8_t  naluType = 0;         // 1=P, 5=IDR, 7=SPS, 8=PPS
    bool     isKeyframe = false;   // 是否关键帧
    bool     fuStart = false;      // FU-A 开始位
    bool     fuEnd = false;        // FU-A 结束位
    bool     isComplete = true;    // 逻辑判定：S...E 是否齐全

    // --- [新增] 健康状态评价 ---
    enum Health { HEALTHY, DAMAGED, CRITICAL };
    Health   healthStatus = HEALTHY; 
};
```

---

## 4. RTP 诊断引擎逻辑 (Implementation)

### 4.1 RTP Seq 间隙检测 (Gap Detector)
RTP 包头有 16-bit 序列号，每个包递增 1。
- **算法**：`uint16_t gap = currentSeq - lastSeq - 1;`
- **逻辑**：如果 `gap > 0`，说明中间丢了包。标记 `hasSeqGap = true` 并记录 `lossCount`。

### 4.2 NALU 完整性校验 (FU-A Logic)
H.264 大帧（如 IDR）会被拆成多个 RTP 包传输：
- **正常**: 收到 `fuStart=1` -> 若干 `fuStart=0, fuEnd=0` -> 收到 `fuEnd=1`。
- **截断 (Truncated)**: 收到下一个 `fuStart=1` 或新时间戳，但上一个 `fuEnd=1` 仍未出现。标记帧为 **DAMAGED**。
- **残片 (Fragment)**: 收到 `fuStart=0` 且之前没有匹配的 `fuStart=1`。

### 4.3 FU-A 标记参考表
| 状态 | 标记 | 含义 |
|---|---|---|
| Start=1, End=1 | `S` | 完整小帧（单包 NALU） |
| Start=1, End=0 | `S` | 帧开始，等待后续分片 |
| Start=0, End=1 | `E` | 帧正常结束 |
| 只有 Start 没有 End | `S!` | **帧截断**，花屏风险 |
| 只有 End 没有 Start | `?E` | **帧残片**，前半丢失 |

### 4.4 花屏判定逻辑 (Qualitative Analysis)
- **IDR 帧截断/丢失** -> **必然花屏 (CRITICAL)**，直到下一个完整 IDR。
- **P 帧截断/丢包** -> **可能花屏 (DAMAGED)**，参考帧损坏产生残影。

---

## 5. 可视化升级方案 (UI/UX)

### 5.1 GOP Bar 标色语义
不再显示 "SHADOW" 文字，改用颜色传达诊断结论：
- **深绿色 (#28A745)**：完美 IDR（关键帧全齐）。
- **浅绿色 (#94D3A2)**：完整 P 帧。
- **大红色 (#DC3545)**：受损 IDR -> **必然花屏警告**。
- **橙黄色 (#FD7E14)**：受损 P 帧 -> **马赛克/残影警告**。

### 5.2 警示 UI 元素
- **警示三角**：在受损帧下方绘制红色向上小三角。
- **丢包数字**：在红/橙块中心直接标注 `[丢 N 包]`。

---

## 6. 全景矩阵与跨页联动

### 6.1 哨兵与法医模式
- **播放页 (哨兵)**：实时定性。告诉用户“什么时候花屏了”。
- **矩阵页 (法医)**：宏观定量。坐标 `X = seq % 100`, `Y = seq / 100`。展示万级报文矩阵。

### 6.2 联动跳转
点击 GOP Bar 上的红块 -> 发送信号 -> 自动切换 Tab -> 矩阵页自动定位并高亮异常区间。

---

## 7. 总结与对比

### 7.1 分阶段验证表
| 阶段 | 验证方法 | 失败现象 | 追溯手段 |
| :--- | :--- | :--- | :--- |
| **1. 模型** | 编译成功 | 编译报错 | 检查头文件语法 |
| **2. 引擎** | 日志输出 Seq Gap | 日志无输出或数据乱码 | 检查 RTP Header 偏移量 |
| **3. UI** | 模拟丢包，GOP Bar 变红 | 色块不变色或颜色错乱 | 检查 PacketSummary 传递 |
| **4. 联动** | 点击 GOP 跳转矩阵页 | 不跳转或矩阵页白屏 | 检查信号槽连接 |

### 7.2 诊断能力对比
| 维度 | 影子信号 (新) | Probe (TShark) |
|---|---|---|
| RTP 丢包 | ✅ Seq 间隙 | ✅ 原始捕获 |
| 花屏判定 | ✅ IDR 完整性分析 | ✅ 深度分析 |
| 权限要求 | ❌ 无 (User Mode) | ✅ 高 (Admin/Npcap) |
| 可靠性 | ✅ 极高 (解码链路共生) | ⚠️ 一般 (受限于系统权限) |

---

## 8. 本轮问题复盘与已采取措施 (2026-05-09)

### 8.1 用户可见问题
- **SDP 翻译“时好时坏/第二次启动又废”**
  - 表现：第一次启动翻译正常，后续启动翻译内容丢失或变得极简。
- **丢帧/花屏检测“一开始红黄（可能误报），然后一直绿”**
  - 表现：点击开始分析后短时间出现红/橙提示，随后长时间全绿；即使肉眼已花屏也不变色。

### 8.2 根因定位 (Root Causes)
- **[SDP] 多来源 SDP 覆盖导致信息丢失**
  - **Player 路径**：`RTSPPlayerController` 会从 FFmpeg `extradata` 重建更“丰富”的 SDP 信息（`profileLevelId`、`sprop-parameter-sets` 或 H.265 的 `sprop-vps/sps/pps`）。
  - **Analyzer 路径**：`RTSPAnalyzerThread/SDPParser` 解析 RTSP DESCRIBE 原始 SDP（部分设备 SDP 很简陋，可能只有 `rtpmap`，无 `fmtp`）。
  - 后到的简陋 SDP 会覆盖先到的丰富 SDP，导致 UI 翻译退化。

- **[TShark] 本地 RTP 真值在 UI 转换中被丢弃 → 永远绿**
  - `TSharkParserWorker` 已实现 `rtpSeq` 连续性跟踪，能产出：
    - `hasRtp`
    - `rtpSeq`
    - `isLoss` / `isDisorder`
  - 但 `RTSPAnalysisPage.cpp` 在 `TSharkPacket -> PacketSummary` 时只拷贝了 `timestamp/protocol/src/dst/length/info`，导致：
    - `rtpSeq/isLoss/isDisorder` 丢失
    - `healthStatus` 始终保持默认 `HEALTHY`
    - GOP Bar 读取 `PacketIndexManager::getFrameHealthStatus()` 永远是绿

- **[Probe] PACKET_INDEX 解码字段未落地 (历史问题，已修复)**
  - `ProbeClient` 读取到 `status`、`rtpSeq` 等字段但未写回 `pkt`，导致后端真值无法影响 UI。

- **[Analyzer] H.265 合规性误报 + 到达间隔热身误报**
  - H.265 情况下，FFmpeg 解码回调的 `pictType` 不会产生 VPS/SPS/PPS 类型，导致 `m_hasSeenVps/Sps/Pps` 长期为 `false`，首个 IDR 易被判定为不合规（红）。
  - `arrivalAnomalyDetected` 在均值未收敛时容易在开头触发误报（橙/红）。

### 8.3 已落地修复措施 (Code Changes)
- **[SDP] fmtp 的 profile-level-id 大小写归一化**
  - 位置：`SDPParser::parseFmtpAttribute`
  - 措施：`profile-level-id` 解析时 `toUpper()`，避免翻译器按大写匹配失败。

- **[SDP] 多来源 SDP 合并而非覆盖**
  - 位置：`RTSPAnalysisPage::onSdpParsed`
  - 措施：新 SDP 缺字段时，从 `m_lastSdpInfo` 补齐 `profileLevelId/spropParameterSets/attributes(sprop-*)`。

- **[Probe] PACKET_INDEX 反序列化字段补全**
  - 位置：`ProbeClient::processMessage(PACKET_INDEX)`
  - 措施：将 `status/rtpSeq/videoFrameNo/healthStatus/hasSeqGap/lossCount` 等写回 `PacketSummary`，并基于 `status` 映射 `DAMAGED/CRITICAL`。

- **[TShark] 传递 RTP 真值到 PacketSummary 并触发 GOP Bar 更新**
  - 位置：`RTSPAnalysisPage.cpp` 中 `packetsReceivedBatch` 的 TShark 转换逻辑
  - 措施：
    - `pkt.hasRtp -> summary.rtpSeq`
    - `pkt.isLoss -> summary.healthStatus=CRITICAL, hasSeqGap=true, lossCount=1`
    - `pkt.isDisorder -> summary.healthStatus=DAMAGED, hasSeqGap=true`
    - 为 TShark 包补齐 `videoFrameNo`（按时间戳从 `m_gopHistory` 反推）
    - 非 HEALTHY 时 `updateGopBar()` 立即重绘

- **[Analyzer] H.265 合规性/到达间隔误报降噪**
  - 位置：`RTSPAnalyzerThread::recordFrameData`
  - 措施：
    - H.265 的“缺参数集”仅在 **SDP 也无参数集**且超过一定热身后才报错
    - 到达间隔异常检测加入前 10 帧宽限期

### 8.4 验证清单 (你用来判断是否真正解决)
- **SDP 翻译稳定性**
  - **期望**：连续多次点击“开始分析”，SDP 翻译不再从“丰富”退化为“极简”。
  - **观察点**：video 的 `profileLevelId`、H.265 的 `sprop-vps/sps/pps` 是否能持续显示（如果设备 SDP 本身没有 fmtp，则依赖 Player 路径补齐）。

- **丢包/乱序可视化**
  - **期望**：当 TShark 报 `isLoss/isDisorder` 时，GOP Bar 立即出现橙/红，并显示 `L:n`。
  - **观察点**：`PacketIndexManager::getFrameHealthStatus(videoFrameNo)` 的返回应随 TShark/Probe 真值变化。

### 8.6 核心攻坚：彻底解决 GOP Bar 持续红条问题 (2026-05-11)

#### 8.6.1 假阳性根因分析 (Found 3 False Positive Sources)
在“影子信号”上线后，用户反馈 GOP Bar 出现“一开始绿，后面全红”的现象。经深度分析定位到以下三个非流问题的系统误报：
1.  **[合规性检测] FFmpeg 内部消耗参数集导致的漏检 (主因)**
    -   **逻辑缺陷**：原逻辑依靠 `pictType` 识别 SPS/PPS 帧。但 FFmpeg 解码时会在内部消耗参数集，永远不会作为独立 NALU 帧通过回调输出；且 FFmpeg 枚举中 `pictType 7` 实际上是 BI 帧而非 SPS。
    -   **后果**：由于无法检测到 In-Band SPS/PPS，系统认为流不合规，导致每个 IDR 帧都被打上 `CRITICAL` 标签（大红条）。
2.  **[时间戳检测] 启动期 PTS 非单调跳变**
    -   **逻辑缺陷**：某些摄像头在启动瞬间 PTS 会从大值跳回小值。原逻辑对 PTS 非单调极为敏感，一旦发生即判定为 `DAMAGED`。
3.  **[网络检测] 到达间隔 (Arrival Anomaly) 阈值过严**
    -   **逻辑缺陷**：阈值设为 `2.0x avg` 且 `> 50ms`。在 VBR 码流或正常网络抖动下极易触发，产生假阳性。

#### 8.6.2 彻底修复措施 (The Fixes)
1.  **[降噪] 引入 FFmpeg 解码器真值作为“双重认证”**
    -   **逻辑重塑**：不再仅凭“是否看到 SPS/PPS”来判定合规。
    -   **措施**：捕获 FFmpeg 原始日志中的 `error/corrupt/damaged` 关键字。只有当“参数集缺失”且“FFmpeg 明确报错”时，才标记为 `CRITICAL`。FFmpeg 只要能解码，就证明参数集必然存在（虽然回调里看不到）。
2.  **[容错] 建立 PTS 跳变与抖动的宽限期**
    -   **措施 1**：PTS 检查引入 3000ms 宽容度，忽略启动瞬间的小幅非单调跳变。
    -   **措施 2**：到达间隔异常检测阈值放宽至 `3.5x avg` 且 `> 100ms`，热身期从 10 帧延长至 30 帧。
3.  **[重置] 状态变量单话路生命周期化**
    -   **措施**：将所有 `static` 局部变量（`avgInterval`、`lastArrivalTime` 等）全部改为成员变量，并在每次 `startAnalysis` 时显式重置，防止旧会话数据污染新会话。

#### 8.6.3 验证结果
-   **修复前**：正常流在播放 2 秒后固定全红。
-   **修复后**：正常流 GOP Bar 稳定保持绿色；只有人为注入丢包或网络极度拥塞时，才会精准出现橙/红块。

---

## 9. 总结：最近工作与 Git 提交
-   **SDP 稳定性**：通过“按 Key 合并”与“富信息保护”策略，彻底解决 SDP 翻译丢失 `profile-level-id` 的难题。
-   **健康诊断精准化**：解决了由于 FFmpeg 内部机制导致的参数集误报，实现了 GOP Bar 的“高置信度”显示。
-   **影子信号闭环**：完成了从 NALU 解析、合规检查到 UI 实时渲染的完整闭环，影子信号已成为排查花屏的首要参考。
