# RTSP Analyzer 开发计划与性能基准 (Development Roadmap & Baselines)

## 1. 核心路线图 (Development Roadmap)

### 1.1 第一阶段：基础协议闭环 (已完成)
- [x] RTSP/SDP 真实信令拦截（基于日志重组）
- [x] 实时视频流播放与解码（H.264/H.265 自适应）
- [x] 基于帧间隔的 QoS 统计模型（码率、抖动、丢包估算）
- [x] NALU 类型识别与泳道图可视化（Phase 1 突破）

### 1.2 第二阶段：深度分析增强 (进行中)
- [ ] **RTP/RTCP 报文级解析**：
    - 开发 Wireshark 风格的结构化解析面板。
    - 实现基于 RTCP LSR/DLSR 的真实 RTT 计算。
- [ ] **NALU 深度拆解**：
    - 识别 FU-A 分片并展示拼帧过程。
    - 解析 SPS/PPS 详细参数（Profile, Level, 分辨率）。

### 1.3 第三阶段：专家系统与导出
- [ ] **自动化合规性评分**：实现 `ComplianceScorer` 的各项评分细则。
- [ ] **多格式报告导出**：Markdown (Mermaid 图表)、JSON 原始数据、PDF 诊断简报。
- [ ] **TShark 集成**：利用 Wireshark 引擎进行离线深度包分析。

---

## 2. 线程模型 (Thread Model)

目前系统采用三层线程架构，确保 UI 响应灵敏且分析不丢包：

- **UI 主线程 (Main Thread)**:
    - 负责窗口渲染、QCustomPlot 图表绘制、Mermaid 脚本注入。
    - 通过信号槽接收分析结果，不执行任何 IO 或重计算。
- **视频播放线程 (Player Thread)**:
    - 核心：FFmpeg `av_read_frame` -> `avcodec_receive_frame`。
    - 任务：解复用、解码、RGB 转换。
    - 交互：通过 `frameReceived` 信号向 UI 发送图像，向分析线程同步帧大小。
- **协议分析线程 (Analyzer Thread)**:
    - 任务：异步解析 FFmpeg 日志（RTSP 信令）、统计 RTP/RTCP 状态、执行 NALU 解析。
    - 缓冲：使用 `m_ffmpegLogQueue` 缓冲海量日志，避免阻塞播放流程。

---

## 3. 性能与时间基准 (Baselines)

### 3.1 性能预期
- **内存占用**: 
    - 待机: ~80MB
    - 1080P 播放分析: < 350MB (主要受 FFmpeg 缓存和 QWebEngine 影响)
- **CPU 使用率**:
    - 单路 1080P 30fps: < 15% (i7 级别 CPU)
- **分析延迟**:
    - 信令重组延迟: < 50ms
    - QoS 数据刷新周期: 1000ms

### 3.2 时间戳模型
- **Session Time**: 以连接成功时刻为 `T=0`。
- **Timestamp 同步**:
    - 使用 `QDateTime::currentMSecsSinceEpoch()` 作为全局系统参考时钟。
    - RTP 时间戳需根据 SDP 中的时钟频率（如 90kHz）转换为毫秒偏移。
