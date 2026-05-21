# 🚫 严重声明：禁止使用假数据（Fake Data）

## ⚠️ 重要规则

**Shadow Packets 是允许的，但必须使用真实RTP端点，严禁硬编码127.0.0.1！**

---

## 问题历史和修复

### 问题：Shadow Packet使用假IP
- **时间：** 2026年5月
- **症状：** 所有Deep Diagnosis数据都显示127.0.0.1
- **根因：** Shadow packets硬编码srcIp="127.0.0.1", dstIp="127.0.0.1"

### 解决方案：使用真实RTP端点

**正确做法：**
```cpp
// ✅ RTSPAnalyzerThread发送shadow packet但不硬编码IP
nccs::PacketSummary pkt;
pkt.srcIp = "";  // 空值，让UI填充
pkt.dstIp = "";  // 空值，让UI填充
pkt.truthSource = PacketSummary::SHADOW;
emit shadowPacketReceived(pkt);

// ✅ RTSPAnalysisPage在UI层修复RTP端点
const auto& streams = m_sessionStore.rtpStreamSummary();
if (!streams.isEmpty()) {
    const auto& firstStream = streams.first();
    packet.srcIp = firstStream.srcEndpoint.split(':').first();  // 真实IP！
    packet.dstIp = firstStream.dstEndpoint.split(':').first();  // 真实IP！
}
```

**错误做法：**
```cpp
// ❌ 硬编码假IP
pkt.srcIp = "127.0.0.1";
pkt.dstIp = "127.0.0.1";
```

---

## Shadow Packets 使用场景

Shadow packets是FFmpeg解码过程中生成的诊断包。用途：

1. **补充真实数据** - 当TShark/Probe没有运行时提供数据
2. **包含NALU解析** - 提供FFmpeg解码的H.264细节
3. **健康诊断** - 检测序列号间隙、帧损坏、RTP异常

**关键规则：**
- ✅ 允许使用shadow packets
- ✅ 必须从sessionStore获取真实RTP端点
- ✅ 如果无法获取真实端点，则不显示数据
- ❌ 严禁硬编码127.0.0.1或任何假IP

---

## 数据优先级

Deep Diagnosis优先级（从高到低）：

1. **TShark 真实网络包** ← 优先使用
2. **Probe后端数据** ← 优先使用  
3. **Shadow packets + 真实RTP端点** ← 当TShark/Probe不可用时
4. ~~Shadow packets + 假IP~~ ← **禁止！**

---

## 代码审查清单

添加任何Deep Diagnosis相关代码时检查：

- [ ] 所有IP地址都有真实来源（srcIp, dstIp不为空或硬编码)
- [ ] 如果是shadow packet，必须从sessionStore.rtpStreamSummary()获取端点
- [ ] 如果无法获取真实端点，则skip该packet（不显示数据）
- [ ] 没有硬编码的127.0.0.1或localhost
- [ ] truthSource=SHADOW的包必须有有效的srcIp/dstIp

---

## 实现细节

### RTSPAnalyzerThread (生产层)
```cpp
// 发送shadow packet，不填IP
nccs::PacketSummary pkt;
pkt.srcIp = "";      // 留给UI层填充
pkt.dstIp = "";      // 留给UI层填充
pkt.healthStatus = health;
pkt.truthSource = PacketSummary::SHADOW;
emit shadowPacketReceived(pkt);
```

### RTSPAnalysisPage (消费层)
```cpp
// 接收shadow packet，填充真实IP
connect(m_analyzer, &RTSPAnalyzerThread::shadowPacketReceived, 
    this, [this](PacketSummary packet) {
    
    // 1. 检查是否有真实数据源
    if (tsharkActive || probeLinked || backendFresh) {
        return;  // 有真实数据，跳过shadow
    }
    
    // 2. 从sessionStore获取真实RTP端点
    const auto& streams = m_sessionStore.rtpStreamSummary();
    if (streams.isEmpty()) {
        return;  // 没有真实端点，不显示
    }
    
    // 3. 填充真实IP
    auto& firstStream = streams.first();
    packet.srcIp = firstStream.srcEndpoint.split(':').first();
    packet.dstIp = firstStream.dstEndpoint.split(':').first();
    
    // 4. 添加到管理器
    m_packetManager->addPacket(packet);
});
```

---

## 如果没有真实RTP端点？

**那么就不要显示shadow packet数据。**

```cpp
const auto& streams = m_sessionStore.rtpStreamSummary();
if (streams.isEmpty()) {
    qDebug() << "Skip shadow packet: no RTP endpoint available";
    return;  // 不显示，避免显示假数据
}
```

---

## 参考资源

- Shadow packet发送：`RTSPAnalyzerThread.cpp` 行 446-503
- Shadow packet处理：`RTSPAnalysisPage_Connections.cpp` 行 156-190
- RTP端点源：`RTSPAnalysisPage.h` - m_sessionStore.rtpStreamSummary()
- 真实数据模型：`RTSPDataModels.h` - PacketSummary, RTPStreamInfo

---

**最后更新：2026-05-21**
**状态：✅ 修复完成 - Shadow packets恢复但使用真实RTP端点**

