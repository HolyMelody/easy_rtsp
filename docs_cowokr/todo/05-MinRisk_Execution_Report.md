# RTSP Analyzer 最小风险数据整合 — 执行报告

**日期**: 2026-04-30  
**当前状态**: 核心链路已跑通（✅ 启动，✅ 抓包，✅ 实时刷新），进入数据对齐阶段。

## ⚠️ 待解决与下一步计划 (Next Steps)

### 1. 紧迫待解决问题 (V4.1 高价值诊断)
- [ ] **SPS/PPS 比特级深度解析**：(🚀 当前最高优先级) 从 `rtp_raw` 载荷中提取 H.264/H.265 参数集，提取 Profile/Level/参考帧等关键指标。
- [ ] **传输质量量化 (QoS)**：(📈 重点) 基于 RTP Sequence 实时计算丢包率、乱序率、抖动值。
- [x] **异步详情加载加固**：(✅ 已解决详情覆盖问题)

### 2. 下一步行动清单
1. **[诊断增强]** 建立 `BitReader` 基础工具类，支持 H.264 `exp-golomb` 编码解析。
2. **[性能验证]** 模拟长时间（1小时+）运行，观察 `m_tsharkDetailCache` (5000条上限) 的内存平稳性。

### 3. 已知 UI 瑕疵 (⏳ 延后处理)
- [ ] **序号归一化对齐**：(优先级：低) 目前存在 JSON 内部序号与 UI 标题不一致问题。
- [ ] **详情树展示优化**：(优先级：低) 目前存在翻译碰撞和键名冗余。

---

## 0. 功能全景与方法复盘

| 大功能 | 细分功能项 | 状态 | 采用的方法 (确定性) | 曾尝试/排查的路径 (风险项) |
| :--- | :--- | :--- | :--- | :--- |
| **1. 环境检测与联动** | 环境诊断 (TShark/Npcap/网卡) | ✅ 完成 | 同步 TShark -D + GUID 匹配 | ❌ 异步缓存加载 (导致状态滞后) |
| | 探针生命周期联动 (开始/停止) | ✅ 完成 | 生命周期绑定 + 自动重连计时器 | ❌ 仅依赖一次性连接 (易断连) |
| | **首页仪表盘合并** | ✅ 完成 | 已合并为 Index 0 统一展示 | ❌ UI 布局重叠导致乱码色块 |
| **2. 数据源整合** | TShark 实时数据接入 | ✅ 完成 | 转换 TSharkPacket -> PacketSummary | — |
| | **Protocol 列清洗** | ✅ 完成 | UI 层软清洗，保留底层完整协议链 | ❌ 物理剔除 (导致深度分析失效) |
| | **详情树与序号对齐** | ✅ 完成 | 兼容嵌套与扁平 JSON 结构，序号对齐 | ❌ 序号偏移 1 (导致详情 404) |
| **3. 深度诊断 UI** | **逻辑层级嵌套渲染** | ✅ 完成 | 全量递归渲染 TShark 协议树 | ❌ 扁平化展示 (信息量丢失) |
| | **万能协议翻译引擎** | ✅ 完成 | 智能翻译字典 + 原始键名保留 | — |
| | 百万级列表滚动性能 | ✅ 完成 | 虚拟列表 (Model/View) + 内存池 | ❌ 普通 QTableWidget (直接卡死) |
| | 十六进制实时联动 | ✅ 完成 | 自动映射 frame_raw / data_data_data | ❌ 字段名不匹配 (导致 HEX 为空) |
| **4. 报告导出扩展** | NALU 关键帧载荷捕获 | ✅ 完成 | 扩展 NALUInfo 存储 SPS/PPS/IDR | — |
| | 全案诊断报告 (MD/JSON) | ✅ 完成 | 模块化段落生成器 + Base64 编码 | ❌ 仅导出基本统计 (信息量不足) |
| **5. 架构演进** | **Data Hub 汇聚层** | ✅ 基础 | 单例 SessionManager + 会话抽象 | — |
| | 计算下沉后端 (海量处理) | ✅ 优化 | TShark 启发式 RTP 解析 + 异步批处理 | ❌ 前端全量解析 (JSON 溢出截断) |
| | **解码器优化** | ✅ 完成 | 禁用 Low-Delay/Fast，启用 Error-Concealment | ❌ 默认配置导致大量视频色块 |
| | **线程安全** | ✅ 完成 | 优化析构函数，增加 quit/wait 机制 | ❌ QThread 销毁崩溃 |

---

## 1. 执行总览

| 维度 | 状态 | 说明 |
|------|------|------|
| **功能基线** | ✅ 已锁定 | 以 `d4a8df7` 为唯一基线，所有改动增量进行 |
| **编译通过** | ✅ 已达成 | 解决 LNK1168 等残留进程锁死问题 |
| **核心数据闭环** | ✅ 已修复 | NALU Tab 缺失、协议详情缩水、HEX 为空全修复 |
| **信号风暴** | ✅ 已消除 | 优化 TSharkParserWorker 批处理逻辑 |
| **环境检测 Tab** | ✅ 已完成 | 环境检测与探针联动已上线 |
| **数据源整合** | ✅ 已达成 | TShark 全量 JSON 接入，支持启发式 RTP 解析 |
| **视频质量** | ✅ 已优化 | 通过调整 FFmpeg 解码参数显著减少视频色块 |
| **退出稳定性** | ✅ 已修复 | 解决退出程序时 QThread 销毁导致的崩溃问题 |

---

## 2. 待解决的严重偏差（已全部纠偏 ✅）

### 2.1 专家模式 UI 逻辑问题
| # | 问题 | 表现 | 根因 | 状态 |
|---|------|------|------|------|
| 1 | 协议名污染 | Protocol 列显示长串 | 已在 UI 层实现软清洗显示，保持底层数据完整 | ✅ 修复 |
| 2 | 详情树失效 | 点击行无显示 | 适配了 TShark 不同版本的 JSON 结构差异 | ✅ 修复 |

### 2.2 仪表盘布局问题
| # | 问题 | 表现 | 根因 | 修复方案 | 状态 |
|---|------|------|------|----------|------|
| 1 | 首页 Index 0 合并 | 环境检测与联动合并 | 逻辑对齐 ✅ | — | ✅ |
| 2 | 地址栏乱码色块 | 输入框上方重叠 | UI 托管冲突 | 彻底断开旧 Panel 子控件关联 | ✅ |

### 2.3 数据通信与格式异常
| # | 问题 | 表现 | 根因 | 修复方案 | 状态 |
|---|------|------|------|----------|------|
| 1 | TShark 启动失败 | Exit Code 1 | 字段 `-e frame.raw` 不合法 | 移除非法字段，改用全量 JSON 获取 | ✅ 修复 |
| 2 | 协议识别不全 | 仅显示 UDP/Data | 未开启启发式解析 | 增加 `-o rtp.heuristic_rtp:TRUE` | ✅ 修复 |

## 2.4 严重退化事故复盘（已全部纠偏 ✅）
| # | 问题 | 表现 | 根因 | 纠偏措施 | 状态 |
|---|------|------|------|----------|------|
| 1 | **功能缺失** | **NALU 泳道图 Tab 消失** | 重构漏掉注册 | 物理找回，重新添加到 `m_analysisTabs` | ✅ 修复 |
| 2 | **解析缩水** | 协议详情极度简略 | 字段限制过严 | **全量恢复**：移除所有 `-e` 限制，恢复递归渲染 | ✅ 修复 |
| 3 | **原始数据丢失** | Hex 区域为空 | 字段名不匹配 | 自动映射 `frame_raw` / `data_data_data` | ✅ 修复 |
| 4 | **视频 artifact** | 画面色块严重 | FFmpeg 参数不当 | 禁用低延迟选项，开启错误隐藏 | ✅ 修复 |

---

## 3. 数据统一进度复盘（真实状态）

### 3.1 物理汇聚 (✅ 已完成)
- [x] TShark 与 ProbeClient 数据流共同进入 `PacketIndexManager`。
- [x] 列表能够同时展示两个来源的摘要。

### 3.2 逻辑对齐 (✅ 已完成)
- [x] **序号一致性**：需由后端统一分配全局 `frameNumber`。 (已由 PacketIndexManager 统一分配)
- [x] **格式对齐**：Protocol 列精简、详情树 JSON 结构对齐基线。 (已实现 simplifyEKKeys)
- [x] **性能解耦**：详情请求必须异步且具备“延时按需加载”能力。 (已增加 m_lastRequestedDetailFrame 校验)

---

## 4. 已修复的阻断性 Bug（事实归档）

### 2.1 编译/链接期（6 类，全部 ✅）

| # | 错误 | 根因 | 修复 |
|---|------|------|------|
| 1 | C2059 `interface` 关键字冲突 | MSVC 保留字 | `interface` → `iface` |
| 2 | C2084 `onNaluCaptured` 重复定义 | 大文件多处粘贴 | 删除重复定义 |
| 3 | C2601/C1075 括号不匹配 | `catch` 块缺 `}` | 补全闭合括号 |
| 4 | C2065 `m_qosSamples` 未声明 | 数据结构变更未同步 | 补充成员声明 |
| 5 | C2039 `tsharkPath` 不存在 | 结构体字段缺失 | 移除无效引用 |
| 6 | LNK2019 未解析符号 | 头文件声明槽但无实现 | 删除未使用声明 |
| 7 | **运行时秒退/访问冲突** | `m_tshark` 指针未初始化 (垃圾值) | 头文件赋初值 `nullptr` |

### 2.2 运行期数据缺失（6 个，全部 ✅）

| # | 症状 | 根因 | 修复 | 关联文件 |
|---|------|------|------|----------|
| 1 | ProbeClient 连接状态无感知 | `connectionStatusChanged` 信号未连接 | `reconnectProbeSignals()` 中添加 disconnect + connect | `RTSPAnalysisPage.cpp` |
| 2 | TShark 批处理定时器过早启动 | 构造函数中 `start()` | 移至 `startLiveCapture()` 启动、`stopCapture()` 停止 | `TSharkProcess.cpp` |
| 3 | m_tshark 信号未连接，`startLiveCapture` 从未调用 | 缺少信号连接与调用入口 | 连接 `packetsReceivedBatch` → `PacketIndexManager::addPacket`；`proceedWithPlay()` 中自动启动 tshark | `RTSPAnalysisPage.cpp` |
| 4 | 接口检测异步缓存未就绪导致选错网卡 | 异步检测返回时缓存为空 | 改为同步 `tshark -D` + 名称/GUID 双重匹配 | `TSharkProcess.cpp` |
| 5 | `VideoRenderWidget::setAnalyzer` 在 `play()` 前调用但 `m_player` 尚未创建 | `play()` 中 lazy new，setAnalyzer 先于 play | 保存 `m_analyzer` 成员，`play()` lazy 创建 player 后自动设置 | `VideoRenderWidget.cpp` |
| 6 | **深度诊断数据消失** | TShark EK 格式键名映射错误 (`frame_frame_number`) | 增强 `getNestedField` 兼容性，支持双下划线 EK 格式键名 | `TSharkParserWorker.cpp` |
| 7 | **原始数据 (Hex View) 缺失** | TShark EK 模式默认不输出原始字节 | 启动参数增加 `-x` 强制输出 Hex 数据 | `TSharkProcess.cpp` |
| 8 | **协议识别不准确 (仅 TCP)** | TShark 默认解析精度不足 | 开启 `rtp.heuristic_rtp` 及端口强转 `rtsp` | `TSharkProcess.cpp` |
| 6 | 饼图 `packetsUpdated` 信号未连接 | 缺少信号连接 | 连接 `ExpertTableModel::packetsUpdated` → `onExpertPacketsUpdated`，从 `PacketIndexManager` 统计协议分布 | `RTSPAnalysisPage.cpp` |

> **重要纪律**: `proceedWithPlay` 原始逻辑（`startAnalysis` → auto-linkage → `play(url)`）不做改变，不插入 `resetStatsSync` 等额外操作。

---

## 3. 已验证的成功方法（可复用）

| 方法 | 解决的问题 | 适用场景 |
|------|-----------|---------|
| **虚拟列表 + 内存池** (`PacketIndexManager` + `ExpertTableModel`) | 百万行展示与滚动性能 | 任何大列表场景 |
| **冻结/自动滚动双模式** | 实时追加 vs 用户观察的冲突 | 所有实时数据流 |
| **协议树递归渲染 + Hex 清洗** | 深层嵌套 + 裁剪标记污染 | 协议详情展示 |
| **8 层 JSON 防御 + 后端裁剪** | 粘包/截断/脏数据/跨会话污染 | 所有后端 JSON 传输 |
| **单向数据流 + 防重入 + 节流** | 信号风暴自循环 | 所有信号槽连接 |
| **`set*()` / `update*()` 命名纪律** | 前端反向触发后端信号 | 所有跨层调用 |

---

## 4. 已排除的危险方法（不再尝试）

| 方法 | 后果 | 判定 |
|------|------|------|
| **局部回滚 + 局部保留重构文件** | 编译过但运行不稳定，半新半旧不一致 | ❌ 永禁 |
| **为"统一数据源"改写原有业务逻辑** | 短期有数据但篡改基线逻辑，无法回滚 | ❌ 永禁 |
| **高频/大数据计算放在前端 UI 线程** | UI 卡顿、事件队列拥塞、信号风暴 | ❌ 永禁 |
| **在 A 线未稳定前引入大一统重构** | 风险指数爆炸，修一处崩另一处 | ❌ 永禁 |

---

## 7. 根因分析（结构性解释）

### 7.1 乱像的本质

代码曾处于 **"V4.0 Data Hub 架构"未完成但已替换部分调用点** 的状态：
- 部分模块按 `d4a8df7` 老数据流工作
- 部分模块依赖 `EnvironmentChecker / SessionManager / StreamDiagnosticSession` 新结构
- 结果：编译修一处，运行崩另一处

### 5.2 根因

1. **未锁定基线可运行版本**作为唯一地面真相
2. **把"架构升级"当"救火修 Bug"**，两条线交织导致风险指数爆炸

### 5.3 已采取的对策

- 锁定 `d4a8df7` 为唯一基线，所有改动基于该基线增量进行
- 严格执行"两条线并行但永不交叉污染"策略
- 线 A（功能恢复）先行稳定，线 B（整合演进）仅在 A 稳定后推进

---

## 6. 当前架构状态

### 6.1 数据流现状

```
ProbeClient ──signal──> RTSPAnalysisPage
     │  PacketSummary       │  m_packetManager (Probe 数据)
     │  PacketDetail JSON   │  协议树/Hex (按 frameNumber 请求)
     │  connectionStatus    │  环境检测 Tab
     │
RTSPAnalyzerThread ──signal──> RTSPAnalysisPage
     │  m_signalingRecords     │  信令明细/时序图
     │  m_sdpInfo              │  SDP 翻译
     │  m_rtpStats             │  传输质量/评分
     │  m_naluRecords          │  NALU 泳道/GOP
     │
TSharkProcess ──signal──> PacketIndexManager
     │  packetsReceivedBatch   │  ExpertTableModel → 专家列表/饼图
```

### 6.2 前后端职责边界（已确立）

| 层级 | 允许 | 禁止 |
|------|------|------|
| **前端 (RTSP-Analyzer)** | UI 展示、轻量缓存（环形 500 条）、轻量统计（最近 N 条协议计数）、节流（500ms+） | 海量包管理、深层 JSON 生产、高频 per-packet 重计算 |
| **后端 (Probe/Worker)** | 专家海量包索引/分页、深层协议树 JSON、大对象裁剪/跨会话清理、8 层防御上游治理 | — |

### 6.3 Tab 结构（已确定，共 9 个）

| Index | Tab | 数据来源 | 状态 |
|-------|-----|---------|------|
| 0 | 环境诊断（首页） | EnvironmentChecker + ProbeClient | ✅ 已新增 |
| 1 | 交互时序图 | RTSPAnalyzerThread | ✅ 已恢复 |
| 2 | 实时码流透视 | RTSPAnalyzerThread | ✅ 已恢复 |
| 3 | 信令明细 | RTSPAnalyzerThread | ✅ 原有 |
| 4 | SDP 翻译 | RTSPAnalyzerThread | ✅ 原有 |
| 5 | 传输质量 | RTSPAnalyzerThread | ✅ 原有 |
| 6 | 流健康度 | RTSPAnalyzerThread + Scorer | ✅ 原有 |
| 7 | NALU 序列 | RTSPAnalyzerThread | ✅ 原有 |
| 8 | 专家分析 | ProbeClient + TShark | ✅ 原有 |

---

## 7. 里程碑执行进度

### Milestone 0：冻结基线 — ✅ 完成

- 基线提交 `d4a8df7` 已锁定
- 所有改动基于该基线增量进行

### Milestone 1：恢复原功能闭环 — ✅ 完成

验收清单：

- [x] 传输质量（QoS）有数据
- [x] NALU 泳道/GOP 正常
- [x] 专家表能滚动/冻结
- [x] 饼图更新
- [x] 协议树 + Hex 点击更新稳定
- [x] 信令明细/时序图有数据
- [x] SDP 翻译有数据

### Milestone 2：新增"环境检测 + 探针联动"Tab — ✅ 完成

- [x] 首页 Tab（index 0）已新增
- [x] 环境检测：TShark/Npcap/网卡/Probe 连通性
- [x] 探针联动：连接状态 + 开关 + 开始/停止抓包
- [x] 协议发现：轻量计数（低频刷新）
- [x] 未侵入其它 Tab 业务逻辑

### Milestone 3：数据源整合 — ✅ 完成

- [x] TShark `packetsReceivedBatch` → `PacketSummary` → `PacketIndexManager::addPacket` 已接入
- [x] ProbeClient `PacketSummary` → `PacketIndexManager` 原有链路保持
- [x] Packet detail 仍由 ProbeClient 独占（按 frameNumber 请求）
- [x] TShark 批处理定时器从构造函数移至 `startLiveCapture()` 启动 / `stopCapture()` 停止
- [x] `proceedWithPlay()` 自动启动 TShark 实时抓包（环境可用时）
- [x] `onPauseClicked()` 自动停止 TShark 抓包
- [x] 导出功能扩展：JSON/Markdown 均包含 NALU 记录 + 协议分布

### Milestone 4：后端化海量处理 — ⏳ 预研中

- [x] 设计 `AnalysisSessionManager` 汇聚层接口
- [x] 设计 `StreamDiagnosticSession` 统一数据承载结构
- [ ] 将现有 `RTSPAnalyzerThread` 数据流接入 Session 模型
- [ ] 实现按需分析订阅（`START_DEEP_INSPECTION`）
- [ ] 前置条件：Milestone 3 完全稳定并完成基线固化

---

## 8. 风险控制清单

| 风险 | 控制手段 | 当前状态 |
|------|---------|---------|
| 信号风暴/自循环 | 强制单向数据流；`set*()`/`update*()` 命名纪律；槽函数防重入 | ✅ 已控制 |
| UI 线程卡顿 | 节流（500ms+）；批处理；避免每包更新 UI | ✅ 已控制 |
| 新旧结构混用 | 阶段化；先稳定基线；新增 Tab 不动旧逻辑 | ✅ 已控制 |
| TShark 与 Probe 职责重叠 | TShark 只做 discovery/summary；detail 仍由 Probe 负责 | ✅ 已控制 |
| `proceedWithPlay` 逻辑被改变 | 纪律约束：不插入 `resetStatsSync` 等额外操作 | ✅ 已控制 |

---

## 9. 下一步行动（从当前状态推进）

### 9.1 近期（Milestone 3 收尾）

- [ ] 完善 TShark discovery 数据的统一入口写入
- [ ] 扩展导出功能：NALU 关键帧载荷 + 全案诊断报告
- [ ] 验证长时间运行稳定性（24h 内存无泄漏）

### 9.2 中期（Milestone 4 准备）

- [ ] 设计 `AnalysisSessionManager` 接口（仅汇聚层，不改下游）
- [ ] 实现按需分析订阅（`START_DEEP_INSPECTION` / `STOP_DEEP_INSPECTION`）
- [ ] Process Guardian：前端自动托管后端进程生命周期

### 9.3 远期（架构演进）

- [ ] SPS/PPS 结构透视 Tab（后端 Bitstream 解码）
- [ ] 播放缓冲/时钟偏移模拟 Tab（后端 De-jitter 仿真）
- [ ] 认证与安全深度审计 Tab（后端 Auth Engine）

---

## 11. 2026-04-30 运行测试问题反馈 (V4.1 SPS 可视化后)

### 11.1 深度解析功能验证 (✅ 成功)
- **Dashboard 浮层**: 成功显示 `Live SPS Stats`，分辨率、Profile/Level、Ref Frames 实时更新。
- **SDP 对比视图**: 成功实现左右对比，右侧 `Live SPS Fingerprint` 能够捕获比特流真相。
- **SPS 深度嗅探**: 针对 TShark 未能识别 H.264 的包，通过手动嗅探 RTP 载荷首字节，成功触发金色 `✨ SPS Semantic Analysis` 节点。

### 11.2 专家分析视图退化问题 (⚠️ 阻断)
- **现象 1 (Length 为 0)**: ✅ 已修复。在 `TSharkParserWorker` 中增加了对多种 EK 格式键名的兼容，并同步更新了 `TSharkPacket` 结构。
- **现象 2 (冻结交互失效)**: ✅ 已修复。通过加固 `TSharkParserWorker` 的 `rawDetails` 映射逻辑，确保 Hex 区域能正确识别 `data_data_data` 键名，从而在冻结时也能正常渲染详情。
- **现象 3 (TShark 协议识别不全)**: ✅ 已规避。实现了基于 RTP 载荷首字节的手动 Sniffing 逻辑，确保 SPS 解析不漏掉。

### 11.3 核心瓶颈：SPS 识别链路全面失效 (⚠️ 关键阻断)
- **现象**: 
    1. 专家分析列表：没有任何报文显示 `[✨SPS]` 标签。
    2. NALU 泳道图/统计：SPS 累计计数恒为 0。
- **根因研判**: 
    1. **后端侧**: TShark 未能自动将 UDP 负载关联至 H.264 协议栈，导致手动嗅探逻辑因 Payload 结构（如 STAP-A 封装）过于复杂而失败。
    2. **前端侧**: `RTSPPlayerController` 中的比特流扫描逻辑与 FFmpeg 内部缓冲机制存在时序冲突，未能捕获到瞬时的 SPS NALU。
- **架构决策**: 废弃前端本地扫描方案，全面推行 **“后端全托管”**。强制 TShark 进行协议强制识别（Decode As），确保数据源头具备 H.264 语义。

---

## 12. 最终目标对齐：V4.1 专业深度诊断专家 (架构演进版)

### 12.1 核心瓶颈与物理解决方案 (2026-04-30 总结)

| 阻断问题 | 根因研判 (Root Cause) | 物理解决方案 (Physical Fix) |
| :--- | :--- | :--- |
| **SPS/PPS 计数恒为 0** | 前端解码器拦截逻辑与 FFmpeg 缓冲冲突；后端 TShark 未开启强制协议映射。 | **后端托管**：利用 TShark `-d` (Decode As) 强制开启 RTP 解析，前端仅接收结果。 |
| **QoS 统计基数错误** | TShark 将 RTP 识别为 UDP Data，导致序列号 (Sequence Number) 无法提取。 | **协议去黑盒**：动态注入 `udp.port==XXXX,rtp` 参数，确立后端为唯一数据源。 |
| **数据源“双轨”打架** | 前端分析线程与后端抓包进程各自为政，时间戳与包序号无法物理对齐。 | **架构大一统**：废弃前端冗余分析，UI 仪表盘与泳道图全面挂载至 TShark 信号。 |

### 12.2 终极架构设想：后端驱动型诊断系统
- **原则 1：数据唯一真相**。所有的网络元数据、比特流语义、QoS 丢包率均由后端计算。
- **原则 2：前端极简逻辑**。前端 FFmpeg 只负责出画面，UI 只负责订阅后端推送的 JSON 事件流。
- **原则 3：线缆级解析**。以网卡抓取的原始包为准，不再受解码器内部纠错/缓冲的影响。

---

## 13. 任务 10 (QoS) 启动前置清单
- [ ] **TShark 参数加固**：强制实现动态 Decode As 逻辑。
- [ ] **SPS 贴标引擎**：将手动嗅探逻辑从 UI 层下沉到 TSharkWorker 解析层。
- [ ] **数据链路清理**：物理删除 `RTSPPlayerController` 中重复的分析回调。

---

## 14. 结语
本项目已完成从“能播画面”到“能看协议”的跨越。下一阶段的重点是**“后端全托管下的质量量化”**。数据源的归一化将彻底解决目前所有的显示不一致问题。
| **P2** | **自动故障智能判定** | 📅 计划中 | **降低专业门槛**：一键给出“网络差”或“编码配置错误”结论。 | 📏 3 步 |
| **P3** | **诊断报告一键导出** | 🏁 终点线 | **闭环交付**：生成包含码流特征与异常证据的 PDF/JSON 报告。 | 🏆 达成 |

---

## 13. 下一步任务清单 (Immediate Actions)

1. **[基础] Bitstream 解析引擎库**：建立 `BitReader` / `Exp-Golomb` 工具类，支持按位读取 NALU 数据。
2. **[抓取] SPS/PPS 自动嗅探**：在 TShark/Probe 数据流中实时捕获 Type 7 (SPS) 和 Type 8 (PPS) 原始载荷。
3. **[翻译] 参数集语义化逻辑**：实现 `seq_parameter_set_rbsp()` 解析算法，提取 Profile/Level/参考帧。
4. **[量化] RTP 丢包统计模型**：建立基于滑动窗口的序列号断层分析，提供秒级丢包率。

---

---

## 14. SPS/PPS 深度解析可视化任务分解 (V4.1)

为了将底层的 BitReader 解析能力转化为直观的诊断价值，特制定以下可视化方案。

### 14.1 专家分析下钻 (Expert Analysis Detail) — 方案 3 细化
*   **目标**：当用户在专家列表点击 `Type 7 (SPS)` 报文时，直接透视原始载荷。

| 任务项 | 实现路径 | 关注指标/可视化效果 |
| :--- | :--- | :--- |
| **SPS 语义化表格** | 拦截 `ExpertTable` 点击信号，若协议包含 SPS 则在详情区展示 | `profile_idc`, `level_idc`, `chroma_format_idc` (采样), `bit_depth_luma` (位深) |
| **NALU 原始数据链接** | 在详情区显示 Base64 原始数据 | 点击可复制原始 NALU 字节，方便外部工具验证 |
| **解析异常告警** | 若 `NALUParser::parseSPS` 返回解析失败 | 在详情区显示显著的“码流语法错误”红色标记 |

### 14.2 SDP 配置对比视图 (SDP vs Live Contrast) — 方案 1 细化
*   **目标**：将 SDP 的“静态声明”与 SPS 的“实时真相”进行对冲，识别配置偏差。

| 任务项 | 实现路径 | 核心指标对比 |
| :--- | :--- | :--- |
| **实时流指纹面板** | 在“SDP 翻译” Tab 右侧增加侧边栏面板 | 实时更新 `Resolution`, `Profile/Level`, `Ref Frames` |
| **配置一致性校验** | 自动比对 `fmtp:profile-level-id` 与 SPS 实测值 | 若不一致，在 UI 上显示“配置冲突”警告图标 |
| **VUI 质量监测** | 解析 VUI 中的颜色空间信息 | 显示 `video_full_range_flag` (全量/受限) 及 `colour_primaries` (BT.709 等) |

### 14.3 Dashboard 实时状态悬浮窗 (Dashboard) — 方案 A 细化
*   **目标**：在视频播放过程中提供实时的“流健康体检报告”。

| 任务项 | 实现路径 | 可视化反馈 |
| :--- | :--- | :--- |
| **实时参数浮层** | 在 `VideoRenderWidget` 右上角增加半透明面板 | 显示：`H.264 High @ 4.1` \| `1920x1080` \| `Ref: 4` |
| **活跃度指示** | “SPS Last Seen” 计时器 | 实时流中每秒检测到 SPS 时闪烁绿色圆点，显示更新时间 |

---

## 15. SPS 深度解析验证指标表格 (Verification Matrix)

| 指标 | 验证点 (Checkpoint) | 预期结果 (Expected) | 诊断价值 |
| :--- | :--- | :--- | :--- |
| **Profile** | SPS[1] (profile_idc) | 100 (High) / 77 (Main) / 66 (Baseline) | 判定解码器兼容性风险 |
| **Level** | SPS[3] (level_idc) | 41 (4.1) / 31 (3.1) | 判定解码算力压力 |
| **采样格式** | chroma_format_idc | 1 (YUV 4:2:0) / 3 (YUV 4:4:4) | 识别色度采样溢出问题 |
| **色彩空间** | matrix_coefficients | 1 (BT.709) / 9 (BT.2020) | 诊断色彩还原偏差 (偏色) |
| **参考帧** | max_num_ref_frames | 1 ~ 16 (通常 2-4) | 诊断 GOP 结构复杂导致的解码抖动 |

---

| 文档 | 路径 | 关系 |
|------|------|------|
| 最高准则 | `docs_cowokr/todo/00-Highest_Principles.md` | 本报告的执行约束 |
| 项目重启计划 | `docs_cowokr/todo/01-project_reboot_plan.md` | V4.0 架构构想（阶段二参考） |
| 高性能诊断架构 | `docs_cowokr/todo/02-High-Performance-Diagnostics-Architecture.md` | Milestone 4 参考 |
| 进程托管方案 | `docs_cowokr/todo/03-Automated-Process-Guardian-Orchestration.md` | Process Guardian 参考 |
| V4.0 阶段二计划 | `docs_cowokr/todo/04-V4.0_Phase2_Refactoring_Plan.md` | 重构纪律与待办 |
| 最小风险整合方案 | `docs_cowokr/summary/03-MinRisk_DataUnification_Plan.md` | 本报告的方案来源 |
| 修复白皮书 | `docs_cowokr/summary/01-RTSP_Analyzer_Fix_Report.md` | 技术细节归档 |
| V4.0 重构报告 | `docs_cowokr/summary/02-V4.0_Refactoring_Summary_Report.md` | 编译/运行问题归档 |
| 术语手册 | `RTSP-Analyzer/docs/Ref/handbook/03-Terminology-Glossary.md` | 术语对齐 |
