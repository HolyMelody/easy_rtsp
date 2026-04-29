# RTSP Analyzer 全量化指标深度参考手册 (Quantization Reference)

## 1. 协议交互层 (Protocol Signaling Layer)

### 1.1 RFC 2326 状态机合规评分 (RFC Compliance)
- **数据来源**: 实时拦截的 RTSP 文本报文，经 `RTSPHeaderParser` 结构化为 `SignalingRecord`。
- **采集方法**: 在 `RTSPAnalyzerThread` 中通过 `av_log_set_callback` 拦截 FFmpeg 的 `libavformat` 内部输出，实时解析 `RTSP` 标签行的 Method 和 Status Code。
- **量化标准**:
    - **基础权重**: 100 分。
    - **必备信令缺失**: 缺少 `DESCRIBE` 扣 25 分，缺少 `SETUP` 或 `PLAY` 扣 40 分。
    - **异常状态码**: 401 (需认证) 正常；404/403/500 等非预期错误按发生频率 `log2(count)` 比例扣分。
    - **信令时序**: `SETUP` 必须在 `DESCRIBE` 之后，否则认定为非标准实现。
- **量化意义**: 衡量设备 RTSP 协议栈的健壮性。低分通常预示着与不同 VMS 平台集成时可能出现握手失败或断流。

### 1.2 SDP 描述标准度评分 (SDP Standard)
- **数据来源**: `AVFormatContext` 内部的 `sdp_info` 指针（FFmpeg 5.x+）及 DESCRIBE 响应 Body。
- **采集方法**: `SDPParser` 按照 RFC 4566 逐行正则解析。
- **量化标准**:
    - **核心字段完整性 (Mandatory Fields)**: 检查 `v=`, `o=`, `s=`, `c=`, `t=`, `m=` 是否齐全，每缺失一项扣 10 分。
    - **FMTP 参数解析**: 针对 H.264/H.265，检查 `a=fmtp` 中是否存在 `packetization-mode`, `profile-level-id` (H.264) 或 `sprop-vps/sps/pps`。
    - **控制 URL 有效性**: `a=control` 字段是否包含有效的 track 选择路径。
- **量化意义**: SDP 是播放器初始化解码器的“说明书”。评分低意味着某些播放器可能因无法识别参数而导致“只有声音没图像”或“解码器初始化失败”。

---

## 2. 码流微观特征层 (Codec Health Layer)

### 2.1 GOP 稳定性指标 (GOP Stability)
- **数据来源**: NALU 类型流中的 IDR 帧标志位。
- **采集方法**: `RTSPAnalyzerThread::recordFrameData` 实时计算相邻两个 IDR 帧的时间戳增量 (`pts_delta`) 和帧个数增量。
- **量化标准**:
    - **移动平均算法**: 计算最近 10 个 GOP 的 `avgGopLength`（平均长度）和 `avgGopDuration`（平均时长）。
    - **抖动计算**: `jitterRatio = abs(current_length - avg_length) / avg_length`。
    - **评分公式**: `score = 100 * (1 - jitterRatio * 2.0)`，通过 0.7/0.3 权重平滑融合。
    - **视觉阈值**: 
        - 🟢 **85-100%**: 固定 GOP 长度，利于点播索引。
        - 🟡 **60-85%**: 开启了动态 GOP (Adaptive I-Frame)，属于正常优化范畴。
        - 🔴 **<60%**: 严重不稳定，通常由编码器丢帧或网络拥塞导致。
- **量化意义**: 衡量视频源的“确定性”。不稳定的 GOP 会导致 NVR 录像回放时的跳转卡顿和文件切片不均匀。

### 2.2 NALU 合规性与传输模式 (NALU Compliance)
- **数据来源**: 对 RTP Payload 的头部进行比特级解析（H.264: 5bit type; H.265: 6bit type）。
- **采集方法**: `NALUParser` 状态机记录。
- **量化标准**:
    - **带内参数集检测 (In-Band SPS/PPS)**: IDR 帧前是否紧跟 SPS(7)/PPS(8)。
    - **模式判定**:
        - **OutOfBand**: 参数集仅在 SDP 中声明（常见于标准 RTSP）。
        - **InBand**: 参数集随码流发送（常见于不稳定网络）。
        - **Hybrid**: 双向声明，最为稳健。
    - **异常扣分**: 出现孤立的 Slice 帧而无参数集（且 SDP 亦无）时，判定为 0 分。
- **量化意义**: 决定了客户端是否能“随机切入播放”。低分意味着用户打开视频时可能需要等待数秒才能出图。

### 2.3 PTS 时序平滑度 (Timing Smoothness)
- **数据来源**: 每一帧的 `AVFrame->pts` (Presentation Timestamp)。
- **采集方法**: 使用 Welford’s 迭代算法计算 PTS 增量的标准差 (`ptsJitterMs`)。
- **量化标准**:
    - **理想状态**: PTS 增量应等于 `1000 / fps`（如 33.3ms）。
    - **偏差惩罚**: 抖动 < 2ms 为 100 分；10ms 抖动（微观卡顿）扣 30 分；35ms 抖动（跨帧波动）分数降至 0。
- **量化意义**: 衡量视频渲染的“流畅度”。即使帧率显示正常，高时序抖动也会导致视觉上的“细微拉扯感”或“丢帧感”。

---

## 3. 网络传输质量层 (Transport Layer)

### 3.1 实时传输抖动 (Arrival Jitter)
- **数据来源**: 系统接收 RTP 包的系统时间戳 (Wall-clock time)。
- **采集方法**: 在 `RTSPAnalyzerThread::recordFrameData` 中计算相邻 RTP 包到达时间的偏差，使用指数加权移动平均 (EWMA, 0.7/0.3 权重) 平滑处理。
- **量化标准**:
    - **单位**: 毫秒 (ms)。
    - **评分逻辑**: 反映网络链路的拥塞程度和缓冲区压力。
- **量化意义**: 衡量网络传输的稳定性。抖动持续增大意味着网络交换机排队严重，即将发生丢包。

### 3.2 序列号空洞与丢包率 (Packet Loss)
- **数据来源**: RTP 头部 16-bit 序列号 (Sequence Number)。
- **采集方法**: `RTPStats` 计数器记录 `expectedSeqNum` 与实际 `rtpSeq` 的差异。支持 16 位序列号回绕逻辑处理。
- **量化标准**:
    - **应用层丢包**: 基于序列号连续性计算 `lostPackets`。
    - **乱序检测**: 序列号小于预期但接近时计入 `disorderedPackets`。
- **量化意义**: 衡量传输的可靠性。丢包率 > 1% 即可导致 H.264/H.265 图像参考链损坏，产生花屏。

### 3.3 带宽吞吐与码率波动 (Bitrate Dynamics)
- **数据来源**: `RTPStats::totalBytes` 累积值。
- **采集方法**: `RTSPAnalyzerThread::run` 循环中每秒计算增量，换算为 Kbps。
- **量化标准**: 实时码率与平均码率的离散度。
- **量化意义**: 帮助识别 VBR (可变码率) 编码器的峰值特征，判断是否超过网络物理带宽限制。

---

## 4. 媒体同步层 (Synchronization Layer)

### 4.1 A/V Sync 偏移 (Lip-Sync Offset)
- **数据来源**: 音频与视频 RTP 载荷中的 PTS (Presentation Timestamp)。
- **采集方法**: 记录 `lastAudioPTS` 与 `lastVideoPTS`，计算两者的时轴差值 `avSyncOffsetMs`。
- **量化标准**: 
    - **理想区间**: ±20ms。
    - **报警阈值**: > 100ms。
- **量化意义**: 衡量音视频同步质量。偏移过大导致视觉与听觉不一致（声画不同步）。

### 4.2 RTCP 墙钟同步 (Wall-clock Mapping)
- **数据来源**: RTCP Sender Report (SR) 中的 NTP 时间戳。
- **采集方法**: 拦截解析 RTCP 包中的 `NTP Seconds` 和 `NTP Fraction`。
- **量化标准**: 成功捕获 RTCP SR 包的频率。
- **量化意义**: 提供绝对时间参考，对于多路监控录像的异地对齐至关重要。

---

## 5. 综合健康评估 (Overall Health Score)

- **综合算法**: 
  `Overall = (Signaling_Score * 0.2) + (Transport_Score * 0.3) + (Codec_Score * 0.5)`
- **评分等级与视觉定义**:
    | 分数区间 | 等级 | 视觉表现 (UI) | 运维意义 |
    | :--- | :--- | :--- | :--- |
    | **90 - 100** | 优秀 | 🟢 绿色 / 亮蓝 | 运行状态极佳，符合广播级标准。 |
    | **75 - 89** | 良好 | 🟡 亮黄 | 存在轻微波动，不影响常规使用。 |
    | **60 - 74** | 及格 | 🟠 橙色 | 有明显缺陷，可能存在兼容性或卡顿风险。 |
    | **< 60** | 需改进 | 🔴 鲜红 | 系统极不稳定，需立即检查编码器或网络。 |
