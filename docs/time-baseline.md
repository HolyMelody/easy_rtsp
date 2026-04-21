# 时间基准规范

## 文档版本
- **版本**: 1.0
- **创建日期**: 2026-04-21
- **状态**: 草案

---

## 1. 时间基准定义

### 1.1 主时间基准
**系统时钟**: 使用系统单调时钟（monotonic clock）作为主时间基准

**理由**:
- 单调时钟不受系统时间调整影响
- 提供稳定的计时参考
- 跨平台支持（Windows: `QueryPerformanceCounter`, Linux: `clock_gettime(CLOCK_MONOTONIC)`）

### 1.2 时间戳类型

#### RTP 时间戳
- **单位**: 90 kHz（每秒 90000 个时钟周期）
- **用途**: 媒体流同步
- **基准**: 流开始时间
- **范围**: 0 到 2^32-1（约 13.3 小时循环）

#### NTP 时间戳
- **单位**: 秒（64位固定点数，高32位为秒，低32位为小数部分）
- **用途**: RTCP 同步、网络时钟同步
- **基准**: UTC 1900-01-01 00:00:00
- **精度**: 约 232 皮秒

#### 系统时间戳
- **单位**: 毫秒
- **用途**: 内部计时、延迟计算
- **基准**: 系统启动时间（单调时钟）
- **精度**: 平台相关（Windows ~1ms, Linux ~1ns）

---

## 2. 时间戳转换

### 2.1 RTP 时间戳 → 系统时间戳

**公式**:
```
系统时间戳 = (RTP时间戳 / 90000) * 1000
```

**示例**:
```
RTP时间戳 = 90000 (1秒)
系统时间戳 = (90000 / 90000) * 1000 = 1000ms
```

**实现**:
```cpp
uint64_t rtpToSystemTime(uint32_t rtpTimestamp) {
    return (static_cast<uint64_t>(rtpTimestamp) * 1000) / 90000;
}
```

### 2.2 系统时间戳 → RTP 时间戳

**公式**:
```
RTP时间戳 = (系统时间戳 * 90000) / 1000
```

**示例**:
```
系统时间戳 = 1000ms (1秒)
RTP时间戳 = (1000 * 90000) / 1000 = 90000
```

**实现**:
```cpp
uint32_t systemToRtpTime(uint64_t systemTimeMs) {
    return static_cast<uint32_t>((systemTimeMs * 90000) / 1000);
}
```

### 2.3 NTP 时间戳 → Unix 时间戳

**公式**:
```
Unix时间戳 = NTP时间戳 - 2208988800
```

**说明**: NTP 基准时间 1900-01-01 与 Unix 基准时间 1970-01-01 相差 2208988800 秒

**实现**:
```cpp
uint64_t ntpToUnixTime(uint64_t ntpTimestamp) {
    return ntpTimestamp - 2208988800ULL;
}
```

---

## 3. 抖动计算

### 3.1 RFC 3550 抖动算法

**公式**:
```
J(i) = J(i-1) + (|D(i-1,i)| - J(i-1)) / 16
```

其中:
- `J(i)`: 第 i 个包的抖动值
- `D(i-1,i)`: 第 i-1 个包和第 i 个包的到达时间差
- `J(i-1)`: 上一个抖动值

**到达时间差计算**:
```
D(i-1,i) = (Ri - Ri-1) - (Si - Si-1)
```

其中:
- `Ri`: 第 i 个包的到达时间（系统时间戳）
- `Si`: 第 i 个包的 RTP 时间戳

### 3.2 实现示例

```cpp
class JitterCalculator {
private:
    double m_jitter = 0.0;
    uint32_t m_lastRtpTimestamp = 0;
    uint64_t m_lastArrivalTime = 0;
    bool m_initialized = false;

public:
    void update(uint32_t rtpTimestamp, uint64_t arrivalTimeMs) {
        if (!m_initialized) {
            m_lastRtpTimestamp = rtpTimestamp;
            m_lastArrivalTime = arrivalTimeMs;
            m_initialized = true;
            return;
        }

        // 计算到达时间差
        double arrivalDiff = static_cast<double>(arrivalTimeMs - m_lastArrivalTime);
        double rtpDiff = static_cast<double>(rtpTimestamp - m_lastRtpTimestamp) / 90.0; // RTP 90kHz -> ms

        double D = arrivalDiff - rtpDiff;

        // 更新抖动
        m_jitter = m_jitter + (std::abs(D) - m_jitter) / 16.0;

        m_lastRtpTimestamp = rtpTimestamp;
        m_lastArrivalTime = arrivalTimeMs;
    }

    double getJitterMs() const {
        return m_jitter;
    }
};
```

---

## 4. 延迟计算

### 4.1 单向延迟

**公式**:
```
单向延迟 = 接收时间 - 发送时间
```

**问题**: 发送时间和接收时间不在同一个时钟域，无法直接计算

### 4.2 往返延迟 (RTT)

**使用 RTCP SR/RR 计算**:
```
RTT = (A - LSR) - (DLSR / 65536)
```

其中:
- `A`: 当前时间（NTP 时间戳）
- `LSR`: 最后发送者报告时间戳（NTP 时间戳中间 32 位）
- `DLSR`: 自上次 SR 接收以来的延迟（单位：1/65536 秒）

### 4.3 估计单向延迟

**假设**: 网络双向延迟对称

**公式**:
```
单向延迟 ≈ RTT / 2
```

---

## 5. 跨流同步

### 5.1 同步要求

**场景**: 多路 RTSP 流需要同步显示（如多摄像头监控）

**精度要求**: 时间偏差 < 10ms

### 5.2 同步方法

#### 方法 1: 基于 RTP 时间戳

**步骤**:
1. 选择主流的 RTP 时间戳作为基准
2. 计算其他流与主流的时间戳偏差
3. 调整其他流的显示时间

**公式**:
```
时间偏差 = (从流RTP时间戳 - 主流RTP时间戳) / 90000
```

#### 方法 2: 基于 RTCP 同步

**步骤**:
1. 解析 RTCP SR 包获取 NTP 时间戳
2. 将所有流的 NTP 时间戳转换为统一基准
3. 调整显示时间

**优势**: 使用网络时钟同步，更准确

### 5.3 同步测试

**测试场景**:
- 两路同步 RTSP 流
- 网络条件相同
- 持续播放 10 分钟

**验收标准**:
- 时间偏差 < 10ms
- 无明显帧同步问题

---

## 6. 时钟回滚处理

### 6.1 检测时钟回滚

**方法**: 比较连续的系统时间戳

**检测条件**:
```
if (currentTime < lastTime) {
    // 时钟回滚
}
```

### 6.2 处理策略

**策略 1: 使用单调时钟**
- 使用 `QueryPerformanceCounter` (Windows) 或 `clock_gettime(CLOCK_MONOTONIC)` (Linux)
- 单调时钟不受系统时间调整影响

**策略 2: 记录并警告**
- 检测到回滚时记录警告
- 重新校准时间基准

**策略 3: 相对时间计算**
- 使用相对时间差而非绝对时间
- 减少时钟回滚影响

---

## 7. 实现检查清单

- [ ] 定义时间基准文档（本文档）
- [ ] 实现时间戳转换函数（RTP ↔ 系统时间）
- [ ] 实现抖动计算算法（RFC 3550）
- [ ] 实现延迟计算（RTCP RTT）
- [ ] 实现跨流同步逻辑
- [ ] 实现时钟回滚检测
- [ ] 通过时间戳转换测试
- [ ] 通过抖动计算测试
- [ ] 通过跨流同步测试
- [ ] 通过时钟回滚测试

---

## 8. 参考资料

- RFC 3550: RTP: A Transport Protocol for Real-time Applications
- RFC 2326: Real Time Streaming Protocol (RTSP)
- RFC 5905: Network Time Protocol Version 4 (NTPv4)
- Qt Documentation: QElapsedTimer, QTime
