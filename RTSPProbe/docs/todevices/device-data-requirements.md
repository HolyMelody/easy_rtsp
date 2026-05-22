# RTSP统计分析数据差异问题报告

## 问题描述

当前客户端（RTSP Analyzer）显示的丢帧率为0%，而设备端（RTSP流提供方）统计的丢帧率很高。两者统计结果存在显著差异，需要明确双方统计方法并统一标准。

---

## 当前客户端统计方法分析

### 1. 丢包统计方法

**实现位置**: `RTSPAnalyzerThread::processRTPPacket()`

**统计逻辑**:
```cpp
// 基于RTP序列号（Seq Num）连续性检测
uint16_t seqNum = (data[2] << 8) | data[3];
if (m_rtpStats.totalPackets > 1) {
    uint16_t expected = (uint16_t)(m_rtpStats.lastSeqNum + 1);
    if (seqNum != expected) {
        if (seqNum < expected && (expected - seqNum) < 1000) {
            m_rtpStats.disorderedPackets++;  // 乱序包
        } else {
            m_rtpStats.lostPackets += (uint16_t)(seqNum - expected);  // 丢包
        }
    }
}
```

**丢包率计算**:
```cpp
// TransportHealthScorer::calculatePacketLossRate()
return (stats.lostPackets * 100.0) / stats.totalPackets;
```

### 2. 存在的问题

#### 问题1：序列号回绕处理不完善
- RTP序列号为16位，范围0-65535，会周期性回绕
- 当前代码对回绕情况的处理可能不准确
- **影响**: 序列号回绕时可能误判为大量丢包或大量乱序

#### 问题2：统计范围不同
- **客户端统计**: 网络传输丢包（基于接收到的RTP包）
- **设备端可能统计**: 编码丢帧、发送丢帧、网络丢帧的综合

#### 问题3：时间窗口不明确
- 客户端统计为累计值，从连接开始累计
- 设备端可能使用滑动窗口统计
- **影响**: 短暂网络波动在累计统计中影响较小

#### 问题4：FFmpeg缓冲影响
- FFmpeg内部有缓冲机制，可能重传或丢弃部分包
- 客户端实际统计的是FFmpeg解码后的包，而非原始网络包
- **影响**: FFmpeg可能隐藏了部分网络丢包

#### 问题5：TCP传输特性（最关键）
- 当前强制使用TCP传输（`av_dict_set(&options, "rtsp_transport", "tcp", 0)`）
- TCP有重传机制，网络丢包会被TCP重传
- **影响**: TCP传输下客户端几乎看不到网络丢包

---

## 需要设备端提供的信息

### 1. 丢帧统计方法说明

**请设备端明确**:
- 丢帧统计的定义：
  - [ ] 编码丢帧（编码器产生的帧数 vs 实际发送的帧数）
  - [ ] 发送丢帧（应该发送的帧数 vs 实际发送的帧数）
  - [ ] 网络丢帧（发送的帧数 vs 接收确认的帧数）
  - [ ] 其他定义（请说明）
- 统计时间窗口：
  - [ ] 累计统计（从启动开始）
  - [ ] 滑动窗口（请说明窗口大小）
  - [ ] 其他（请说明）

### 2. RTCP支持情况

**请设备端确认**:
- 是否支持RTCP（RTP Control Protocol）？
  - [ ] 支持 - 请提供RTCP SR/RR包格式说明
  - [ ] 不支持
- 如果支持RTCP，是否包含以下字段：
  - [ ] 发送端包计数（Sender's packet count）
  - [ ] 发送端字节计数（Sender's octet count）
  - [ ] 丢包率（Fraction lost / Cumulative number of packets lost）
  - [ ] 往返延迟（Round-trip propagation delay）

**重要性**: RTCP是RFC 3550标准，提供权威的丢包统计，客户端可直接解析使用。

### 3. 设备端日志/监控接口

**请设备端提供**:
- 是否有实时监控接口？
  - [ ] HTTP API - 请提供API文档
  - [ ] SNMP - 请提供OID列表
  - [ ] 自定义协议 - 请提供协议说明
- 是否有日志文件？
  - [ ] 有 - 请说明日志格式和位置
  - [ ] 无

### 4. 传输模式支持

**请设备端确认**:
- 支持的传输模式：
  - [ ] UDP单播
  - [ ] UDP组播
  - [ ] TCP interleaved
  - [ ] RTSPS（TLS加密）
- 建议的传输模式：
  - [ ] UDP（更真实的丢包统计）
  - [ ] TCP（当前客户端使用）

**重要性**: UDP传输下网络丢包不会被重传，客户端能更准确统计丢包。

### 5. 编码参数

**请设备端提供**:
- 视频编码参数：
  - 帧率（FPS）：_____
  - 码率（Kbps）：_____
  - GOP大小：_____
- 编码丢帧策略：
  - [ ] 固定帧率（网络差时丢帧保持帧率）
  - [ ] 自适应帧率（网络差时降低帧率）
  - [ ] 其他（请说明）

---

## 建议的统一统计标准

### 方案1：基于RTCP的统计（推荐）

**优点**:
- RFC 3550标准，权威可靠
- 双方使用相同数据源，结果一致
- 包含往返延迟、抖动等完整QoS指标

**实施步骤**:
1. 设备端启用RTCP SR/RR发送
2. 客户端解析RTCP包提取丢包率
3. 客户端显示RTCP统计结果

**客户端需要修改**:
- 添加RTCP解析器（参考RFC 3550）
- 在`processRTPPacket`中识别RTCP包
- 提取RTCP RR中的丢包率字段

### 方案2：基于设备端API的统计

**优点**:
- 使用设备端权威数据
- 客户端无需修改统计逻辑

**实施步骤**:
1. 设备端提供HTTP API返回实时统计
2. 客户端定期调用API获取数据
3. 客户端显示设备端统计结果

**API格式建议**:
```json
{
  "timestamp": 1713676800000,
  "statistics": {
    "frame_loss_rate": 5.2,  // 百分比
    "packet_loss_rate": 3.1,  // 百分比
    "bitrate_kbps": 2048,
    "fps": 25.0,
    "rtt_ms": 120
  }
}
```

### 方案3：改进客户端UDP统计

**优点**:
- 客户端自主统计，不依赖设备端
- 更真实的网络丢包反映

**实施步骤**:
1. 客户端切换到UDP传输模式
2. 改进RTP序列号回绕处理
3. 添加RTCP解析验证统计准确性

**需要设备端配合**:
- 确认支持UDP传输
- 提供UDP传输参数（端口、缓冲区大小）

---

## 当前客户端丢包为0的可能原因

根据代码分析，客户端丢包率为0可能由以下原因导致：

### 原因1：TCP传输重传（最可能）
- 当前强制使用TCP传输
- TCP会重传丢失的包
- 客户端看到的是重传后的完整数据流
- **验证方法**: 切换到UDP传输，观察丢包率

### 原因2：序列号回绕误判
- 序列号回绕时，`seqNum - expected`可能为负数
- 当前代码未正确处理所有回绕情况
- **验证方法**: 打印序列号变化，观察回绕时的统计

### 原因3：FFmpeg缓冲隐藏丢包
- FFmpeg内部有jitter buffer
- 可能重传或等待延迟包
- 客户端统计的是解码后的包，而非网络包
- **验证方法**: 使用Wireshark抓包，对比网络包和客户端统计

### 原因4：统计时间差异
- 设备端可能使用滑动窗口统计
- 客户端使用累计统计
- 短暂网络波动在累计统计中影响较小
- **验证方法**: 对比相同时间窗口的统计

---

## 行动建议

### 短期（立即执行）
1. **切换传输模式测试**: 将客户端改为UDP传输，对比丢包率
2. **抓包验证**: 使用Wireshark抓包，对比网络层丢包和客户端统计
3. **联系设备端**: 确认设备端的丢帧统计方法和RTCP支持情况

### 中期（1-2周）
1. **实现RTCP解析**: 添加RTCP SR/RR解析器，提取权威统计
2. **改进序列号处理**: 完善RTP序列号回绕处理逻辑
3. **添加统计对比**: 同时显示网络丢包和设备端丢包

### 长期（1个月）
1. **统一标准**: 与设备端协商统一的统计标准
2. **设备端API**: 如设备端可开发，提供实时统计API
3. **文档完善**: 编写统计方法文档，供双方参考

---

## 附录：客户端当前统计代码位置

| 统计项 | 文件 | 函数/行号 |
|--------|------|-----------|
| RTP包解析 | RTSPAnalyzerThread.cpp | processRTPPacket() (274-349行) |
| 序列号检测 | RTSPAnalyzerThread.cpp | 284-293行 |
| 丢包率计算 | TransportHealthScorer.cpp | calculatePacketLossRate() (112-119行) |
| 抖动计算 | RTSPAnalyzerThread.cpp | 299-321行 |
| 比特率计算 | RTSPAnalyzerThread.cpp | 323-343行 |
| 传输模式设置 | RTSPAnalyzerThread.cpp | 169行（强制TCP） |

---

## 关键代码片段

### 当前传输模式设置
```cpp
// RTSPAnalyzerThread.cpp:169
av_dict_set(&options, "rtsp_transport", "tcp", 0); // 强制TCP
```

### 序列号检测逻辑
```cpp
// RTSPAnalyzerThread.cpp:284-293
uint16_t seqNum = (data[2] << 8) | data[3];
if (m_rtpStats.totalPackets > 1) {
    uint16_t expected = (uint16_t)(m_rtpStats.lastSeqNum + 1);
    if (seqNum != expected) {
        if (seqNum < expected && (expected - seqNum) < 1000) {
            m_rtpStats.disorderedPackets++;
        } else {
            m_rtpStats.lostPackets += (uint16_t)(seqNum - expected);
        }
    }
}
```

---

**报告日期**: 2026-04-21
**版本**: 1.0
