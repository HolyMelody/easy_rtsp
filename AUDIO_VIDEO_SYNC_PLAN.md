# 音视频同步分析系统 - 完整设计方案

## 1. 核心目标

- ✅ **音频解码**：从RTP中提取、解码音频数据（AAC, Opus, G.711等）
- ✅ **同步检测**：精确测量音视频时间延迟和抖动
- ✅ **AI工具化**：数据结构化，供AI诊断调用
- ✅ **可视化展示**：同步状态、延迟图表、频谱波形

---

## 2. 数据结构设计

### 2.1 音频流信息 (`AudioStreamInfo`)

```cpp
struct AudioStreamInfo {
    int payloadType;           // RTP payload type
    QString codec;             // AAC, Opus, G.711, etc.
    int sampleRate;            // 48000, 16000, etc.
    int channels;              // 1=mono, 2=stereo
    int bitrate;               // kbps
    
    // 时序状态
    qint64 firstRtpTimestampUs;    // 第一个RTP时间戳（微秒）
    qint64 firstRealTimeUs;         // 真实接收时间
    int lastSeqNum;                 // 最后一个序列号
    
    // 统计
    int packetsReceived = 0;
    int packetsLost = 0;
    int silenceFrames = 0;          // 静音帧数
    double averageJitterMs = 0.0;   // 抖动均值
};
```

### 2.2 音视频同步指标 (`AudioVideoSyncMetrics`)

```cpp
struct AudioVideoSyncMetrics {
    // 时序对齐
    qint64 timestampMs;                    // 测量时间点
    double videoToAudioDelayMs = 0.0;      // 视频领先音频的延迟
    double maxDelayMs = 0.0;               // 最大延迟
    double minDelayMs = 0.0;               // 最小延迟
    double delayStdDevMs = 0.0;            // 延迟标准差（抖动）
    
    // 同步状态
    enum SyncStatus {
        WAITING_FOR_DATA,      // 等待足够数据
        SYNCHRONIZED,          // 同步 (延迟 < 100ms)
        MILD_DESYNC,          // 轻度不同步 (100-300ms)
        SEVERE_DESYNC,        // 严重不同步 (> 300ms)
        AUDIO_ONLY,           // 仅有音频
        VIDEO_ONLY            // 仅有视频
    } status = WAITING_FOR_DATA;
    
    // 缓冲区状态
    double audioBufferFillPct = 0.0;   // 音频缓冲区填充率
    double videoBufferFillPct = 0.0;   // 视频缓冲区填充率
    
    // 诊断
    QString primaryIssue;              // 主要问题描述
    QStringList secondaryIssues;       // 次要问题列表
};
```

### 2.3 同步采样点 (`AudioVideoSyncSample`)

```cpp
struct AudioVideoSyncSample {
    qint64 timestampMs;
    double delayMs;
    AudioVideoSyncMetrics::SyncStatus status;
    int videoFrameNumber;
    int audioSampleNumber;
};
```

---

## 3. 架构层次

### 3.1 数据层（Probe/Analyzer侧）

**新增文件**：
- `analysis/AudioStreamDecoder.h/cpp` - 音频RTP解码
- `analysis/AudioVideoSyncAnalyzer.h/cpp` - 同步计算引擎
- `analysis/AudioVideoSyncModels.h` - 数据结构定义

**核心职责**：
1. 从RTP流中提取音频payload
2. 调用FFmpeg解码成PCM
3. 维护音频时间戳和缓冲队列
4. 实时计算与视频GOP的时序差
5. 记录同步采样点

### 3.2 UI层（Qt侧）

**新增文件**：
- `ui/qt/AudioAnalysisWidget.h/cpp` - Audio Analysis Tab
- `ui/qt/AudioWaveformWidget.h/cpp` - 波形/频谱展示
- `ui/qt/AudioVideoSyncPanelWidget.h/cpp` - 同步状态面板

**核心职责**：
1. 实时渲染同步延迟曲线
2. 显示波形和频谱
3. 展示缓冲区状态
4. 提供问题诊断界面

### 3.3 AI工具层

**新增工具**：`audio_video_sync_status`

```json
{
  "name": "audio_video_sync_status",
  "description": "Return audio stream metadata and current sync metrics with historical samples.",
  "arguments_schema": {
    "sample_limit": {
      "type": "integer",
      "default": 100,
      "minimum": 10,
      "maximum": 500
    },
    "include_waveform_stats": {
      "type": "boolean",
      "default": true
    },
    "reason": {
      "type": "string",
      "required": true
    }
  },
  "when_to_use": [
    "Diagnose audio/video sync issues",
    "Check if audio is delayed or ahead",
    "Analyze buffer underrun/overflow",
    "Investigate audio dropout or discontinuity"
  ]
}
```

---

## 4. 实现步骤

### Phase 1: 数据采集 (1-2天)
- [ ] 实现 `AudioStreamDecoder`（RTP提取+FFmpeg解码）
- [ ] 实现 `AudioVideoSyncAnalyzer`（时序计算）
- [ ] 集成到 `RTSPAnalyzerThread`（与GOP同步采样）

**输出**：
```cpp
AudioStreamInfo audioInfo;           // 音频流元数据
AudioVideoSyncMetrics currentMetrics; // 当前同步状态
QVector<AudioVideoSyncSample> history; // 历史采样点
```

### Phase 2: AI工具注册 (0.5天)
- [ ] 在 `AiEvidenceProvider` 中实现工具
- [ ] 将采样点序列化为JSON
- [ ] 在 `AiAnalysisOrchestrator` 注册工具
- [ ] 更新工具建议逻辑（同步问题检测）

**工具返回JSON示例**：
```json
{
  "audio_stream": {
    "codec": "AAC",
    "sample_rate": 48000,
    "channels": 2,
    "packets_received": 5420,
    "packets_lost": 3
  },
  "current_sync": {
    "status": "MILD_DESYNC",
    "delay_ms": 150.5,
    "max_delay_ms": 280.3,
    "std_dev_ms": 45.2,
    "primary_issue": "Audio delayed by 150ms relative to video"
  },
  "historical_samples": [
    {"timestamp_ms": 10000, "delay_ms": 50.5, "status": "SYNCHRONIZED"},
    {"timestamp_ms": 10500, "delay_ms": 120.3, "status": "MILD_DESYNC"},
    // ... more samples
  ],
  "recommendations": [
    "Increase audio jitter buffer by 100ms",
    "Check if video is encoded with high latency",
    "Monitor for network packet reordering"
  ]
}
```

### Phase 3: UI展示 (1-2天)
- [ ] 新增 "Audio Analysis" Tab（注册到 `RTSPAnalysisPage`）
- [ ] 实现 `AudioWaveformWidget`（实时波形曲线）
- [ ] 实现同步延迟时间线
- [ ] 添加缓冲区状态指示器

### Phase 4: 诊断集成 (1天)
- [ ] AI问题检测规则（例如"音频滞后"→调用工具）
- [ ] 在 Diagnostic Timeline 中记录同步异常
- [ ] 评分系统集成（同步问题影响分数）

---

## 5. AI工具使用示例

### 用户提问："为什么我的音频有延迟？"

**AI推理步骤**：
1. **工具调用**：调用 `audio_video_sync_status` 获取同步数据
2. **分析**：
   ```
   - 延迟稳定在 +150ms（视频领先）
   - 缓冲区未溢出
   - 无丢包
   ```
3. **诊断**：
   ```
   原因分析：
   ✓ 音视频编码延迟不匹配
     - 视频采用B帧（编码延迟10-30ms）
     - 音频无B帧（编码延迟0-5ms）
   
   ✓ 可能的网络因素
     - 音频RTP到达时间 vs 视频RTP
     - 检查是否音频包在重排队列中
   
   建议操作：
   1. 检查摄像机/编码器配置（视频profile）
   2. 调整播放器音频缓冲 +100ms
   3. 如果严重，考虑同步算法（音视频松散同步）
   ```

### 工具自动调用场景

**场景1**：用户切换到 AI Analysis Tab
```
AI观察到: 音视频延迟波动 45-280ms，状态 MILD_DESYNC
自动建议: "检测到音视频同步问题，建议调用 audio_video_sync_status 了解详情"
```

**场景2**：系统检测到严重不同步事件
```
诊断事件: AUDIO category / warning severity
自动记录: "Audio-video delay exceeded 300ms"
AI可用工具: audio_video_sync_status + gop_nalu_window（关联视频GOP）
```

---

## 6. 数据流图

```
RTP Stream (mixed video + audio)
    ↓
RTSPAnalyzerThread
    ├─ VideoPath: NALUParser → GOP metrics
    │   ├─ Timestamp: RTP ts → Real time
    │   └─ Store: NALUInfo + GOPMetrics
    │
    └─ AudioPath: AudioStreamDecoder → PCM
        ├─ Extract: Audio payload from RTP
        ├─ Decode: FFmpeg audio codec
        ├─ Timestamp: Audio RTP ts → Sample number
        └─ Store: AudioStreamInfo + PCM buffer

AudioVideoSyncAnalyzer (continuous)
    ├─ Input: GOP timestamp + Audio timestamp
    ├─ Compute: Delay = Video_ts - Audio_ts
    ├─ Track: Jitter, buffer fill, status
    └─ Output: AudioVideoSyncMetrics

RTSPAnalysisPage (AI Evidence)
    ├─ AiEvidenceProvider
    │   └─ SessionSnapshot includes: m_audioMetrics
    └─ executeToolCall("audio_video_sync_status")
        └─ Return: JSON with history + recommendations
```

---

## 7. 集成检查清单

- [ ] FFmpeg音频库已在CMakeLists.txt中
- [ ] RTSPAnalyzerThread已有线程安全的数据结构
- [ ] AiEvidenceProvider能访问 SessionSnapshot 的所有数据
- [ ] RTSPAnalysisPage能注册新的Analysis Tab
- [ ] 诊断事件系统已支持 "AUDIO" 类别

---

## 8. 性能考虑

| 指标 | 目标 | 实现策略 |
|-----|------|--------|
| 采样频率 | ~1Hz | 不是每个RTP包都采样，而是每秒1次汇总 |
| 内存 | <10MB | 保持最近3000个同步样本（环形缓冲） |
| CPU | <2% | PCM处理在分析线程，不阻塞UI |
| 延迟检测 | <100ms | 基于RTP时间戳，无需全帧缓冲 |

---

## 9. 测试场景

1. **同步场景**
   - 音视频编码延迟相同 → delay ≈ 0
   
2. **音频滞后**
   - 音频编码慢/网络延迟 → delay = +100ms
   
3. **音频超前**
   - 视频编码多B帧 → delay = -50ms
   
4. **缓冲区饥饿**
   - 网络不稳定 → 频繁切换状态
   
5. **无音频**
   - 纯视频RTSP流 → status = VIDEO_ONLY

---

## 10. 未来扩展

- [ ] 音频质量指标（PESQ, MOS）
- [ ] 同步修正（自动缓冲调整）
- [ ] 多路音轨支持
- [ ] 音频频谱分析和异常检测
