# RTSP Analyzer 线程模型文档

## 文档版本
- **版本**: 1.0
- **创建日期**: 2026-04-21
- **状态**: 草案

---

## 1. 线程架构概述

### 1.1 线程列表

| 线程名称 | 类型 | 职责 | 优先级 |
|---------|------|------|--------|
| 主线程 | Qt GUI | UI渲染、用户交互、事件循环 | 高 |
| RTSP分析线程 | QThread | RTSP连接、RTP/RTCP解析、统计计算 | 高 |
| FFmpeg解码线程 | 内部 | 视频解码、帧提取 | 中 |
| 网络I/O线程 | FFmpeg内部 | RTSP网络通信 | 中 |

### 1.2 线程关系图

```
┌─────────────────────────────────────────────────────┐
│                  主线程 (Qt GUI)                     │
│  - UI渲染 (RTSPAnalysisPage, VideoRenderWidget)      │
│  - 用户交互 (按钮点击、URL输入)                      │
│  - 信号槽通信 (接收分析结果并更新UI)                 │
└──────────────┬──────────────────────────────────────┘
               │ Qt信号槽 (线程安全)
               │
┌──────────────▼──────────────────────────────────────┐
│           RTSP分析线程 (QThread)                    │
│  - RTSP连接管理 (FFmpeg avformat_open_input)       │
│  - RTP/RTCP包解析 (processRTPPacket, processRTCPPacket)│
│  - 统计计算 (丢包率、抖动、码率)                    │
│  - 异常检测 (checkForAnomalies)                     │
│  - 发送信号 (rtpStatsUpdated, anomalyDetected)       │
└──────────────┬──────────────────────────────────────┘
               │ FFmpeg内部调用
               │
┌──────────────▼──────────────────────────────────────┐
│         FFmpeg网络I/O线程 (内部)                     │
│  - RTSP信令收发 (OPTIONS, DESCRIBE, SETUP, PLAY)    │
│  - RTP/RTCP包接收                                   │
│  - TCP/UDP传输管理                                  │
└──────────────┬──────────────────────────────────────┘
               │
┌──────────────▼──────────────────────────────────────┐
│         FFmpeg解码线程 (内部)                       │
│  - 视频解码 (avcodec_send_packet, avcodec_receive_frame)│
│  - 帧转换 (sws_scale)                               │
│  - 帧传递到渲染线程                                 │
└─────────────────────────────────────────────────────┘
```

---

## 2. 线程详细说明

### 2.1 主线程

**职责**:
- UI渲染和布局管理
- 用户交互处理（按钮点击、URL输入、配置修改）
- 接收来自RTSP分析线程的信号并更新UI
- 定时器管理（定期刷新统计数据）

**关键类**:
- `RTSPAnalysisPage`: 主分析页面
- `VideoRenderWidget`: 视频渲染组件
- `MainWindow`: 主窗口

**线程安全**:
- 只通过Qt信号槽与其他线程通信
- 不直接访问共享数据
- UI更新必须在主线程执行

**典型工作流程**:
```
用户点击"开始分析"按钮
  → 主线程发送信号 startAnalysis(url)
  → RTSP分析线程接收信号并开始分析
  → RTSP分析线程定期发送 rtpStatsUpdated(stats) 信号
  → 主线程接收信号并更新UI显示
```

### 2.2 RTSP分析线程

**职责**:
- RTSP连接建立和管理
- RTP/RTCP包解析
- QoS统计计算（丢包率、抖动、码率、延迟）
- 异常检测
- 通过信号向主线程发送更新

**关键类**:
- `RTSPAnalyzerThread`: 分析线程主类
- `RTSPHeaderParser`: RTSP信令解析
- `SDPParser`: SDP解析
- `RTPParser`: RTP包解析
- `RTCPParser`: RTCP包解析
- `JitterCalculator`: 抖动计算
- `TransportHealthScorer`: 传输健康度评分

**线程安全**:
- 使用 `QMutex` 保护共享数据（`m_rtpStats`, `m_signalingRecords`, `m_sdpInfo`, `m_anomalies`）
- 使用 `QMutexLocker` 自动管理锁生命周期
- 通过Qt信号槽向主线程发送数据（线程安全）
- getter方法使用锁保护

**共享数据**:
```cpp
mutable QMutex m_mutex;  // 保护以下数据
RTSPSession m_session;
QVector<SignalingRecord> m_signalingRecords;
SDPInfo m_sdpInfo;
RTPStats m_rtpStats;
QVector<Anomaly> m_anomalies;
```

**典型工作流程**:
```
run() 方法
  → openFFmpegContext() - 建立RTSP连接
  → 循环调用 av_read_frame() 读取RTP/RTCP包
  → processRTPPacket() 或 processRTCPPacket() 解析包
  → 更新 m_rtpStats (加锁)
  → 发送 rtpStatsUpdated(stats) 信号
  → 每100个包发送一次信号
```

### 2.3 FFmpeg网络I/O线程

**职责**:
- RTSP信令收发（OPTIONS, DESCRIBE, SETUP, PLAY, PAUSE, TEARDOWN）
- RTP/RTCP包接收
- TCP/UDP传输管理
- 重传和错误恢复

**特点**:
- FFmpeg内部管理，开发者无法直接控制
- 可能是单线程或多线程（取决于FFmpeg配置）
- 通过回调函数与开发者代码交互

### 2.4 FFmpeg解码线程

**职责**:
- 视频解码（H.264/H.265等）
- 帧格式转换（YUV → RGB）
- 帧传递到渲染线程

**特点**:
- FFmpeg内部管理
- 可配置为同步或异步解码
- 性能关键路径

---

## 3. 线程安全策略

### 3.1 锁策略

#### RTSPAnalyzerThread 锁

**保护对象**:
- `m_session`
- `m_signalingRecords`
- `m_sdpInfo`
- `m_rtpStats`
- `m_anomalies`

**锁类型**: `QMutex`

**使用模式**:
```cpp
// 写操作（分析线程）
{
    QMutexLocker locker(&m_mutex);
    m_rtpStats.totalPackets++;
    m_rtpStats.lostPackets = calculatedLoss;
}

// 读操作（主线程）
RTPStats RTSPAnalyzerThread::getRTPStats() const {
    QMutexLocker locker(&m_mutex);
    return m_rtpStats;  // 返回副本，避免外部持有锁
}
```

**锁粒度**:
- 粗粒度锁：保护多个相关数据结构
- 锁持有时间：短（微秒级）
- 避免嵌套锁（防止死锁）

### 3.2 信号槽通信

**线程安全保证**:
- Qt信号槽默认使用队列连接（`Qt::QueuedConnection`）
- 跨线程信号自动排队，线程安全
- 数据通过拷贝传递，避免共享访问

**示例**:
```cpp
// RTSP分析线程发送信号
emit rtpStatsUpdated(m_rtpStats);  // 自动排队到主线程

// 主线程接收信号（在主线程执行）
connect(m_analyzerThread, &RTSPAnalyzerThread::rtpStatsUpdated,
        this, &RTSPAnalysisPage::updateStats);
```

### 3.3 数据拷贝策略

**原则**:
- getter方法返回数据副本，而非引用
- 避免外部持有锁
- 性能权衡：拷贝开销 vs 锁持有时间

**示例**:
```cpp
// 好的做法：返回副本
RTPStats getRTPStats() const {
    QMutexLocker locker(&m_mutex);
    return m_rtpStats;  // 返回副本
}

// 避免：返回引用（外部可能持有锁）
const RTPStats& getRTPStats() const {
    QMutexLocker locker(&m_mutex);
    return m_rtpStats;  // 危险！
}
```

---

## 4. 死锁预防

### 4.1 锁顺序规则

**规则**:
- 所有锁必须按固定顺序获取
- 避免嵌套锁
- 如必须嵌套，必须按预定义顺序

**当前实现**:
- 只有一个锁（`m_mutex`），无嵌套锁
- 无死锁风险

### 4.2 超时机制

**当前实现**:
- RTSP连接超时：5秒（`stimeout` 参数）
- 解析超时：5秒（解析器超时机制）

**建议**:
- 为所有锁添加超时选项（`QMutex::tryLock(timeout)`）
- 超时后记录警告并降级处理

### 4.3 异常安全

**RAII锁管理**:
```cpp
// 使用 QMutexLocker 自动释放锁
{
    QMutexLocker locker(&m_mutex);
    // 如果异常发生，locker析构时自动释放锁
    m_rtpStats.totalPackets++;
}
```

---

## 5. 性能考虑

### 5.1 锁竞争分析

**当前状态**:
- 主线程：只读操作（getter），持有锁时间短
- 分析线程：写操作，持有锁时间短
- 竞争概率：低

**优化建议**:
- 如果锁竞争成为瓶颈，考虑使用读写锁（`QReadWriteLock`）
- 读操作使用读锁，写操作使用写锁
- 多个读操作可并发执行

### 5.2 信号槽频率

**当前实现**:
- 每100个RTP包发送一次 `rtpStatsUpdated` 信号
- 假设25 FPS，每秒约625个包，每秒约6次信号

**优化建议**:
- 使用定时器定期发送信号（如每200ms）
- 避免高频信号导致UI线程过载
- 可配置信号发送频率

### 5.3 数据拷贝开销

**当前实现**:
- getter返回数据副本
- RTPStats结构体较小（< 1KB）
- 拷贝开销可接受

**优化建议**:
- 如果数据结构变大，考虑使用智能指针共享
- 或使用读写锁允许外部读取持有锁

---

## 6. 模块线程归属

### 6.1 analysis 模块

| 类 | 线程归属 | 线程安全 |
|----|---------|---------|
| RTSPAnalyzerThread | RTSP分析线程 | 内部加锁 |
| RTSPHeaderParser | RTSP分析线程 | 无状态，线程安全 |
| SDPParser | RTSP分析线程 | 无状态，线程安全 |
| RTPParser | RTSP分析线程 | 无状态，线程安全 |
| RTCPParser | RTSP分析线程 | 无状态，线程安全 |
| JitterCalculator | RTSP分析线程 | 无状态，线程安全 |
| TransportHealthScorer | RTSP分析线程 | 无状态，线程安全 |
| ComplianceScorer | RTSP分析线程 | 无状态，线程安全 |

**说明**:
- Parser类为无状态工具类，可在任意线程使用
- Scorer类为无状态计算类，可在任意线程使用
- RTSPAnalyzerThread持有状态，需加锁保护

### 6.2 ui/qt 模块

| 类 | 线程归属 | 线程安全 |
|----|---------|---------|
| RTSPAnalysisPage | 主线程 | 仅主线程访问 |
| VideoRenderWidget | 主线程 | 仅主线程访问 |
| ModernMessageDialog | 主线程 | 仅主线程访问 |

**说明**:
- UI组件必须在主线程创建和访问
- 通过信号槽接收来自其他线程的数据

### 6.3 infrastructure 模块

| 类 | 线程归属 | 线程安全 |
|----|---------|---------|
| Logger | 任意线程 | 内部加锁 |
| FileLogger | 任意线程 | 内部加锁 |
| HttpClient | RTSP分析线程 | 无状态，线程安全 |
| ConnectionMonitor | RTSP分析线程 | 内部加锁 |
| SocketManager | RTSP分析线程 | 内部加锁 |

---

## 7. 未来优化方向

### 7.1 无锁队列

**场景**: 高频RTP包处理

**方案**:
- 使用无锁队列（lock-free queue）传递RTP包
- 减少锁竞争
- 提升吞吐量

**实现库**:
- Boost.Lockfree
- 自定义实现（原子操作）

### 7.2 线程池

**场景**: 多路并发分析

**方案**:
- 使用线程池管理多个RTSP分析线程
- 动态调整线程数量
- 资源限制和负载均衡

### 7.3 异步解码

**场景**: 高分辨率视频解码

**方案**:
- 将FFmpeg解码移至独立线程
- 使用生产者-消费者模式
- 提升UI响应性

---

## 8. 测试策略

### 8.1 线程安全测试

**工具**:
- ThreadSanitizer (TSan) - GCC/Clang
- Helgrind - Valgrind

**测试场景**:
- 并发播放10路流
- 频繁启停分析
- 快速切换RTSP URL

**预期结果**:
- 无数据竞争报告
- 无死锁

### 8.2 性能测试

**指标**:
- 锁持有时间（微秒级）
- 信号槽延迟（毫秒级）
- CPU使用率

**工具**:
- Qt性能分析器
- perf (Linux)
- Windows Performance Analyzer

### 8.3 UI响应性测试

**测试场景**:
- 播放时频繁操作UI
- 滚动统计数据
- 调整窗口大小

**预期结果**:
- UI不卡顿
- 响应时间 < 100ms

---

## 9. 最佳实践总结

### 9.1 线程设计

- **最小化共享状态**: 每个线程尽可能独立
- **使用信号槽通信**: Qt跨线程通信的首选方式
- **返回数据副本**: 避免外部持有锁
- **RAII锁管理**: 自动释放锁，防止死锁

### 9.2 锁使用

- **锁粒度适中**: 保护必要数据，避免过大锁
- **锁持有时间短**: 快速完成操作，释放锁
- **避免嵌套锁**: 按固定顺序获取锁
- **考虑读写锁**: 读多写少场景使用读写锁

### 9.3 性能优化

- **降低信号频率**: 避免UI线程过载
- **批量更新**: 合并多次更新为一次
- **异步处理**: 耗时操作移至后台线程
- **无锁数据结构**: 高频场景考虑无锁队列

---

**文档结束**
