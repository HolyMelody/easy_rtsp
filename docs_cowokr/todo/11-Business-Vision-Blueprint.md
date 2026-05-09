# RTSP Analyzer 后续新功能蓝图 (V4.0)

## 1. 前置依赖
本蓝图中的所有增强功能，默认建立在 `10-Technical-Implementation-Plan.md` 的**最简影子报告方案**已落地的前提上：
- 全生命周期信令 Shadow Log 已可导出。
- 异常点 Snapshot 已可导出。
- UI 列表已瘦身（5000）。

## 2. 核心可视化增强

### A. RTP 丢包指纹可视化 (分阶段实施方案)

#### 阶段 1：数据底座加固 (Data Awareness) - [可验证点：Expert 列表 Loss 标记]
1. **RTP 状态机升级**：在后端 `CaptureContext` 记录每个 RTP 包相对于上一个包的 `expectedSeq`，标记 `isLoss`、`isDisorder`、`isDuplicate`。
2. **内存索引扩展**：`PacketSummary` 结构体增加 2-bit 状态位，确保存储到 `PacketIndexManager` 的每条记录都携带“生存状态”。
3. **UI 反馈**：在 Expert 列表的 `Info` 字段前置显示红色 `[L]` 标签，验证数据捕获的准确性。

#### 阶段 2：微观：GOP 联动丢包密度条 (Micro Strip) - [可验证点：花屏帧与红块对齐]
1. **建立映射表**：在 `PacketIndexManager` 中建立 `FrameNo -> List<SequenceNo>` 的倒排索引。
2. **样式保留原则**：严格保留原有 Apple Style 的体积比例柱状图，不改变其配色和交互逻辑。
3. **语义化诊断行 (New UI Perspective)**：
   - 在 GOP Bar 下方新增独立的一行 **“网络健康状态带 (Network Health Ribbon)”**。
   - **定性标识**：健康帧显示平滑浅绿，异常帧显示亮红。
   - **文字标签**：在红块内直接标注 `[丢 N 包]`，解决单纯像素噪点“看不懂”的问题。
   - **视觉警示三角**：在丢包位置绘制向上指的红色警示三角，建立底层网络丢包与上层视频帧损坏的物理视觉关联。
4. **验证逻辑**：对比视频预览区域的“花屏时刻”与诊断行上的“红块/文字标签”是否完全同步。

#### 阶段 3：宏观：RTP 全景拓扑矩阵 (Macro Matrix View) - [可验证点：模式识别结论]
1. **全量像素映射**：开发独立视图，按 `X = seq % 100`, `Y = seq / 100` 渲染数万个报文的生存状态。
2. **交互联动**：点击矩阵中的任何一个红点，Expert 列表自动定位到物理报文详情。
3. **指纹分析引擎**：对比典型模式（散点/横条/周期缺口），在导出报告时自动生成文字诊断结论。

### B. 时延“水管图” (Latency Pipeline Model)
- **目标**：把“卡”拆解成可以量化的三段：设备内部 / 网络传输 / 客户端缓冲。
- **详细实现步骤**：
  1. **数据捕获层 (RTCP Extraction)**：
     - 从 `RTSPProbe` 捕获 `RTCP SR` (Sender Report) 报文，提取其携带的 **NTP 时间戳** 与 **RTP 时间戳** 映射对。
     - 同时记录客户端收到该包的 **本地系统时间 (Receive Time)**。
  2. **时延拆解算法 (Pipeline Decomposition)**：
     - **设备端/编码时延 (Source Delay)**：计算 `RTP Timestamp` 与 `NTP Timestamp` 的漂移，识别编码器内部的积压（例如 I 帧产生的突发延迟）。
     - **网络传输时延 (Network Latency)**：基于 RTCP 的 `LSR` (Last SR) 和 `DLSR` (Delay since Last SR) 计算往返时延 (RTT)。
     - **客户端抖动缓冲时延 (Jitter Buffer Delay)**：实时监测播放器内部 `Buffer` 的水位深度，即从“报文进入缓冲队列”到“送入解码器”的驻留时间。
  3. **可视化呈现 (Pipeline Visualization)**：
     - **水管模型**：将三段时延以“流动水管”的形式展示，水管的粗细代表瞬时码率，长度代表该段的时延。
     - **拥塞标记**：当某一段水管变成红色且“膨胀”时，直观告知用户瓶颈是在“设备出口”、“运营商骨干网”还是“本地 CPU 瓶颈导致的渲染积压”。
  4. **影子报告集成**：
     - 在导出的 Markdown 报告中生成一份“时延预算表”，明确标出各个阶段的平均时延与峰值波动。

## 3. 诊断与合规性增强

### A. SPS/PPS/VPS 静态对齐报告
- **目标**：从参数集提取 Profile/Level/VUI，形成“设备合规指纹”。
- **输出**：在报告中生成对齐结果（差异点/风险项），供 AI 直接给设备端建议。

### B. SEI 负载监测
- **目标**：在能拿到 SEI 时，用作设备端内部延迟/元数据的补充证据。

## 4. 报告形态升级
- **结构化导出**：MD +（可选）JSON 两种形式。
- **多会话对比**：同一份报告中按 URL 分章节，并提供横向对比摘要。

## 5. 调试与修复记录 (2026-05-09)

### A. 核心编译故障修复 (Compilation Fixed)
- **问题现象**：编译器报大量 `C2597` (illegal reference to non-static member) 错误，指向 `proceedWithPlay` 函数内的成员变量。
- **根本原因**：**头文件与实现文件签名不匹配**。`RTSPAnalysisPage.h` 声明为 1 个参数，而 `.cpp` 定义为 2 个参数。MSVC 因此误将 2 参数版本识别为类外部的“自由函数”，导致其无法访问 `this` 指针。
- **修复方法**：同步 `RTSPAnalysisPage.h` 的声明，增加 `selectedIface` 参数：`void proceedWithPlay(const QString& url, const QString& selectedIface = "AUTO");`。
- **验证结果**：项目已成功通过编译并完成链接，`RTSPAnalyzer.exe` 正常生成。

### B. 探针详情显示修复 (Packet Detail Fix)
- **问题现象**：Expert 列表中所有包均显示“探针未返回详情 (⚠️ 探针未返回详情)”。
- **根本原因**：前端开启了 `setForceOverwriteSequence(true)`。这导致报文在 UI 显示时的序号被重写，而探针后端查询详情（`GET_DETAIL`）依赖捕获时的原始 `frameNumber`。序号不一致导致后端索引查询不到。
- **修复方法**：在分析启动逻辑（`onPlayClicked` 和 `proceedWithPlay`）中强制设置 `m_packetManager->setForceOverwriteSequence(false)`。
- **验证结果**：前后端序号恢复对齐，点击报文可正确触发详情解析，协议树显示正常。

### C. 网卡选择透传优化 (Interface Selection)
- **问题现象**：用户在 UI 选择特定的网卡（如 WLAN），但日志仍显示 `Interface: AUTO`。
- **根本原因**：`onPlayClicked` 在执行“强力清理”的异步路径（`QTimer::singleShot`）时，未将提取到的 `iface` 变量捕获并传递给 `proceedWithPlay`。
- **修复方法**：重构了 `onPlayClicked` 的 Lambda 闭包，确保 `iface` 参数能正确透传至 `proceedWithPlay` 并最终下发给 `sendStartCapture`。
- **验证结果**：日志正确反映用户手动选择的物理网卡名（如 `[CMD] 探针抓包启动: 网卡=WLAN`）。

### D. 探针超时警告压制 (Timeout Warning Throttling)
- **问题现象**：探针未产生数据时，UI 频繁出现 `TIMEOUT` 警告且无法回退。
- **修复方法**：增加了 2000ms 的警告节流逻辑，并确保在探针断开连接时立即重置 `m_useBackendTruth` 标志。
- **验证结果**：警告信息不再刷屏，断开连接后状态恢复正常。

---

## 6. 当前待办 (Urgent Pending)

### A. 探针数据空洞排查 (Probe Data Gap)
- **状态**：**调查中 (Critical)**
- **关联文档**：`@[docs_cowokr/todo/12-Probe-Timeout-Diagnosis-Report.md]`
- **目标**：解决探针虽然连接成功但无报文回调导致频繁触发 `Shadow Signal` 回退的问题。
- **排查重点**：网卡 `AUTO` 锁定逻辑、Npcap 权限以及后端抓包进程的生命周期管理。

