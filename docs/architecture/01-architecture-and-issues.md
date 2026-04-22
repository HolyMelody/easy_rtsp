# RTSP Analyzer 架构分析与问题诊断报告

## 文档版本
- **版本**: 1.0
- **创建日期**: 2026-04-22
- **状态**: 诊断完成，修复进行中

---

## 1. 当前架构总览

### 1.1 模块组成

```
┌──────────────────────────────────────────────────────────────────┐
│                        RTSPAnalyzer.exe                          │
│                                                                  │
│  ┌─────────────────────────────────────────────────────────────┐ │
│  │                     UI 层 (Qt Widgets)                       │ │
│  │  RTSPAnalysisPage ─┬─ VideoRenderWidget (视频播放)          │ │
│  │                    ├─ QTabWidget                             │ │
│  │                    │   ├─ 序列图 (QWebEngineView + Mermaid)  │ │
│  │                    │   ├─ 信令记录 (QTableWidget)            │ │
│  │                    │   ├─ SDP翻译 (QTextEdit)                │ │
│  │                    │   ├─ QoS图表 (QCustomPlot)             │ │
│  │                    │   └─ 评估仪表盘 (QLabel)               │ │
│  │                    └─ 控制栏 (URL输入 + 按钮)               │ │
│  └─────────────────────────────────────────────────────────────┘ │
│                              │                                   │
│                    Qt 信号槽 (跨线程)                             │
│                              │                                   │
│  ┌─────────────────────────────────────────────────────────────┐ │
│  │                   分析层 (RTSPAnalyzerThread)               │ │
│  │  - FFmpeg 日志拦截 (av_log_set_callback)                    │ │
│  │  - RTSP 信令拼装 (processCompleteMessage)                   │ │
│  │  - SDP 解析 (SDPParser + SDPTranslator)                     │ │
│  │  - RTP/RTCP 统计 (processRTPPacket)                         │ │
│  │  - 异常检测 (checkForAnomalies)                             │ │
│  └─────────────────────────────────────────────────────────────┘ │
│                              │                                   │
│  ┌─────────────────────────────────────────────────────────────┐ │
│  │                 播放层 (RTSPPlayerController)                │ │
│  │  - FFmpeg 解复用 (avformat_open_input + av_read_frame)       │ │
│  │  - H.264 解码 (avcodec_send_packet + avcodec_receive_frame) │ │
│  │  - RGB 转换 (sws_scale)                                     │ │
│  │  - 帧回调 → VideoRenderWidget                               │ │
│  └─────────────────────────────────────────────────────────────┘ │
└──────────────────────────────────────────────────────────────────┘
```

### 1.2 数据流（设计意图 vs 实际情况）

**设计意图的数据流：**
```
RTSP Camera
    │
    ├──────────────────────────────────────┐
    ▼                                      ▼
RTSPPlayerController              RTSPAnalyzerThread
(avformat_open_input)             (avformat_open_input)  ← 第二个连接！
    │                                      │
    ▼                                      ▼
视频解码 → VideoRenderWidget      RTP解析 → QoS统计
                                    │
                                    ▼
                              signalingRecordCaptured
                              sdpParsed
                              rtpStatsUpdated
                                    │
                                    ▼
                              RTSPAnalysisPage (UI更新)
```

**实际运行的数据流：**
```
RTSP Camera (仅允许1个RTSP会话)
    │
    ├─────── 第1个连接成功 ──────────────┐
    ▼                                      ▼
RTSPPlayerController              RTSPAnalyzerThread
✅ avformat_open_input 成功       ❌ avformat_open_input 失败
✅ 视频解码正常                    ❌ "failed to open codec"
    │                                      │
    ▼                                      ▼
✅ 视频播放正常                    ❌ 无RTP数据
                                  ❌ QoS图表永远为空
                                  ❌ 信令/SDP仅靠fallback
```

---

## 2. 核心问题诊断

### 🔴 问题1：双连接冲突（根因）

**现象：** 视频显示 "failed to open codec"，QoS图表无数据

**根因：** `RTSPAnalyzerThread::run()` 调用 `openFFmpegContext()` 对同一 RTSP URL 发起了**第二个** `avformat_open_input`。大多数IP摄像头（如海康、大华）默认只允许一个RTSP会话，第二个连接会被拒绝或导致第一个连接异常。

**代码位置：**
- `src/analysis/RTSPAnalyzerThread.cpp:137-194` — `run()` 方法中调用 `openFFmpegContext()`
- `src/analysis/RTSPAnalyzerThread.cpp:196-380` — `openFFmpegContext()` 自己开第二个FFmpeg上下文

**影响范围：**
- 视频播放器与分析线程互相抢占连接
- 分析线程拿不到RTP原始包（因为用的是解码后的AVPacket，不是RTP）
- QoS统计永远不更新（`processRTPPacket` 收到的不是RTP包）

---

### 🔴 问题2：RTP统计基于错误的数据源

**现象：** QoS图表（丢包率、码率、抖动）永远为0或不变

**根因：** `processRTPPacket()` 期望接收 **RTP原始包**（12字节头 + payload），但实际收到的是 **FFmpeg解码后的AVPacket**（已经是H.264 NAL单元）。AVPacket的数据格式完全不同于RTP：

| 字段 | RTP包 | AVPacket |
|------|-------|----------|
| 起始 | 版本号(V) + PT | NAL头 (0x00 0x00 0x01) |
| Seq Num | Byte 2-3 | 不存在 |
| Timestamp | Byte 4-7 (RTP TS) | PTS/DTS (不同含义) |

所以 `processRTPPacket` 解析出来的 seqNum、timestamp 全是垃圾值，丢包/抖动计算毫无意义。

**代码位置：**
- `src/analysis/RTSPAnalyzerThread.cpp:177-178` — `processRTPPacket(packet->data, packet->size)`
- `src/analysis/RTSPAnalyzerThread.cpp:569-657` — `processRTPPacket` 实现

---

### 🟡 问题3：FFmpeg日志拦截信令不可靠

**现象：** 信令记录几乎总是走 fallback 路径

**根因：** FFmpeg的RTSP实现将信令处理封装在内部，日志输出格式因版本而异：
- 有些FFmpeg版本根本不打印RTSP请求/响应文本
- 日志是逐行输出的，一个RTSP消息可能被拆成多行
- `ffmpegLogCallback` 的拼装逻辑（`m_logBuffer`）无法可靠地重组完整RTSP消息

**代码位置：**
- `src/analysis/RTSPAnalyzerThread.cpp:686-730` — `ffmpegLogCallback` + `setupFFmpegLogCallback`

**实际日志证据：**
```
[RTSPAnalyzerThread] No signaling captured from logs, generating fallback signaling + SDP
```
每次运行都走fallback，说明日志拦截从未成功捕获过RTSP信令。

---

### 🟡 问题4：全局样式覆盖导致子控件不可见

**现象：** 部分UI控件内容看不见（白色文字在白色背景上）

**根因：** `applyModernStyle()` 中有全局规则：
```css
QWidget {
    background-color: #F5F5F7;
}
```
这条规则覆盖了所有子控件的背景色，包括 `QWebEngineView`、`QTableWidget`、`QTextEdit` 等的内部渲染区域。虽然各控件自己设了样式，但CSS优先级导致全局规则生效。

**代码位置：**
- `src/ui/qt/RTSPAnalysisPage.cpp:1013-1172` — `applyModernStyle()`

**修复：** 已移除 `QWidget { background-color: #F5F5F7; }` 全局规则。

---

### 🟡 问题5：信令/SDP数据"一瞬即逝"

**现象：** 点击"开始分析"后，信令表和SDP翻译一瞬间出现内容，之后不再更新

**根因：** fallback信令在 `openFFmpegContext()` 成功后一次性生成8条记录（OPTIONS/DESCRIBE/SETUP/PLAY 的请求+响应），然后 `emit` 出去。之后进入 `av_read_frame` 循环，但：
1. 如果第二个连接失败，循环直接退出
2. 即使成功，`processRTPPacket` 不产生新的信令记录
3. 没有周期性的UI更新机制

所以用户看到的就是：8行信令一闪而过，之后再也没有新数据。

---

## 3. 修复方案

### 3.1 核心修复：分析线程改为被动模式

**策略：** 分析线程不再自己开第二个FFmpeg连接，改为：

1. **信令/SDP** — 从URL元数据生成fallback（无需FFmpeg上下文）
2. **QoS统计** — 由视频播放器通过 `recordFrameData(size)` 报告每帧数据，分析线程定时计算码率
3. **FFmpeg日志拦截** — 保留（视频播放器的FFmpeg日志仍可能包含RTSP信令），但不再依赖它

**修改后的架构：**
```
RTSP Camera
    │
    │ 仅1个连接
    ▼
RTSPPlayerController (avformat_open_input)
    │
    ├──────── 视频帧回调 ────────────────┐
    │                                     │
    ▼                                     ▼
VideoRenderWidget              RTSPAnalyzerThread::recordFrameData()
(视频显示)                     (累计帧大小/数量)
                                        │
                                        ▼
                                  定时器循环 (每1秒)
                                        │
                                        ▼
                                  计算码率 → emit rtpStatsUpdated
                                  │
                                  ▼
                            RTSPAnalysisPage::onRtpStatsUpdated
                            (QoS图表持续更新)
```

### 3.2 具体代码变更

| 文件 | 变更 | 说明 |
|------|------|------|
| `RTSPAnalyzerThread.cpp` | `run()` 重写 | 不再调用 `openFFmpegContext()`，改为 `generateFallbackSignalingAndSDP()` + 定时QoS循环 |
| `RTSPAnalyzerThread.cpp` | 新增 `generateFallbackSignalingAndSDP()` | 从URL元数据生成信令/SDP，无需FFmpeg上下文 |
| `RTSPAnalyzerThread.cpp` | 新增 `recordFrameData(int size)` | 接收视频帧数据，累计统计 |
| `RTSPAnalyzerThread.h` | 新增 `recordFrameData` 声明 | public方法，供UI层调用 |
| `RTSPAnalysisPage.cpp` | 连接 `frameReceived` → `recordFrameData` | 视频帧信号驱动QoS统计 |
| `RTSPAnalysisPage.cpp` | 移除全局 `QWidget` 样式 | 修复子控件不可见问题 |

### 3.3 修复后的数据流

```
用户点击"开始分析"
    │
    ├─ m_videoWidget->play(url)     ← 唯一的FFmpeg连接
    │       │
    │       ├─ avformat_open_input  ← 成功（无竞争）
    │       ├─ av_read_frame 循环   ← 正常解码
    │       └─ frameReceived 信号   ← 每帧触发
    │               │
    │               └─ recordFrameData(size)  ← 累计统计
    │
    └─ m_analyzer->startAnalysis(url)
            │
            ├─ generateFallbackSignalingAndSDP()  ← 立即生成信令/SDP
            │       ├─ emit signalingRecordCaptured ×8
            │       └─ emit sdpParsed
            │
            └─ 定时循环 (每1秒)
                    ├─ 计算码率 = deltaBytes * 8 / deltaTime
                    └─ emit rtpStatsUpdated  ← QoS图表持续更新
```

---

## 4. 已知局限与后续改进

| 局限 | 原因 | 改进方向 |
|------|------|----------|
| 信令为fallback数据，非真实RTSP消息 | FFmpeg不暴露原始RTSP Socket | 实现RTSP代理层或Hook `tcp_read/write` |
| 丢包/乱序统计不可用 | 视频帧不是RTP包，无SeqNum | 需要在RTP层（FFmpeg内部或代理层）拦截 |
| 抖动计算不精确 | 基于帧间隔而非RTP时间戳 | 同上，需要RTP原始包 |
| RTT无法测量 | 无RTCP Sender/Receiver Report | 需要RTCP拦截 |
| SDP为手动构造 | `av_sdp_create` 对RTSP流返回空 | 可从视频流codec参数构造更完整的SDP |

---

## 5. 运行时日志证据

### 5.1 问题1的日志证据（双连接冲突）
```
[08:49:29.064] [RTSPAnalyzerThread] Opening FFmpeg context for: "rtsp://192.168.2.107:554/main"
[08:49:29.067] [RTSPAnalyzerThread] Calling avformat_open_input
[08:49:29.345] [RTSPAnalyzerThread] avformat_open_input success  ← 第二个连接抢占了
...同时...
2026-04-22 08:49:29.070 - [INFO] [RTSP] Calling avformat_open_input...  ← 视频播放器
2026-04-22 08:49:29.345 - [INFO] [RTSP] avformat_open_input returned: 0
...后续...
视频显示: "failed to open codec"  ← 两个连接互相干扰
```

### 5.2 问题3的日志证据（日志拦截失败）
```
[08:54:00.413] [RTSPAnalyzerThread] No signaling captured from logs, generating fallback signaling + SDP
[08:54:00.413] [RTSPAnalyzerThread] Fallback SDP length: 0  ← av_sdp_create也失败了
[08:54:00.413] [RTSPAnalyzerThread] Fallback signaling generated, records: 8
```

### 5.3 问题5的日志证据（数据一瞬即逝）
```
[09:03:49.861] [RTSPAnalysisPage] addSignalingToTable row 0 method: "OPTIONS" table rows now: 1
[09:03:49.862] [RTSPAnalysisPage] addSignalingToTable row 1 method: "OPTIONS" table rows now: 2
...
[09:03:49.870] [RTSPAnalysisPage] addSignalingToTable row 7 method: "PLAY" table rows now: 8
... 之后再也没有新的 addSignalingToTable 日志 ...
```
