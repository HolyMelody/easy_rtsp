# GOP 帧颜色指南

## 帧类型颜色编码

当按帧展开时，GopBarWidget 使用以下颜色来区分不同的帧类型：

### 主条颜色（Frame Bar）

| 颜色 | RGB值 | 代表的帧类型 | 说明 |
|------|-------|------------|------|
| 🔴 Apple Red | #FF3B30 | **IDR 帧（I-frame，关键帧）** | H.264/H.265 中的立即解码刷新帧，是 GOP 的起点，包含完整图像信息，不依赖其他帧 |
| 🟢 Apple Green | #34C759 | **SPS/PPS（参数集）** | 序列参数集和图像参数集，包含视频参数信息，通常在每个 GOP 开始时发送 |
| 🔵 Apple Blue | #007AFF | **P 帧、B 帧和其他 NALU** | **所有其他帧类型的默认颜色** |

### 下方健康状态条（Health Ribbon）

在每个帧的下方有一个较小的健康状态条，显示帧的传输状态：

| 颜色 | 代表的状态 | 说明 |
|------|----------|------|
| 🟢 绿色 (#28A745 for IDR, #94D3A2 for others) | **HEALTHY（健康）** | 帧完整，无丢包或损坏，显示 "OK" |
| 🟠 橙色 (#FD7E14) | **DAMAGED（损坏）** | 帧有局部丢包或数据损坏，但仍可部分解码 |
| 🔴 红色 (#DC3545) | **CRITICAL（严重）** | 帧有关键数据丢失，无法正常解码，显示丢包数 |

## 常见场景解读

### 场景 1：健康的流
```
🔴 (I-frame) 🔵 (P-frame) 🔵 (P-frame) 🔴 (I-frame) ...
│健康状态 OK │健康状态 OK │健康状态 OK │健康状态 OK
```

### 场景 2：P 帧丢包
```
🔴 (I-frame) 🔵 (P-frame) 🔵 (P-frame) 
│健康状态 OK │健康状态 OK │DAMAGED 损坏
```
此时 P 帧下方显示橙色，表示该帧有数据丢失。

### 场景 3：关键帧丢失
```
🔴 (I-frame) 🔵 (P-frame) 🔵 (P-frame) 
│CRITICAL 严重│
```
如果关键帧损坏（显示红色），后续所有 P 帧 都无法正确解码。

## 帧没有颜色代表什么？

**当帧下方没有显示颜色时，表示该帧的健康状态为 HEALTHY（健康）**，即：
- ✅ 帧数据完整
- ✅ 无丢包
- ✅ 无数据损坏
- ✅ 显示 "OK" 文本

此时使用默认的浅灰色背景 (#F2F2F7)。

## P 帧"定住"问题修复

**问题描述**：
- P 帧的健康状态不更新，显示较早的状态
- 只有 I 帧的健康状态会往前移动更新

**根本原因**：
增量缓存更新时，只刷新新增帧的健康状态，不刷新已有的 P 帧。

**修复方案**（已实施）**：
在 `GopBarWidget::rebuildFrameCache()` 中：
- 每次增量追加新帧时，同时刷新所有已有帧的健康状态
- 确保 P 帧的状态也能实时更新，不会"定住"
- 特别是 PacketIndexManager 更新了帧丢包信息时，立即同步到显示

**代码位置**：
- 文件：`RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp`
- 方法：`rebuildFrameCache()`
- 行数：约 245-280 行

## 实现细节

### 帧颜色映射函数
```cpp
QColor frameColor(const NALUInfo& nalu)
{
    if (nalu.type == NALUType::IDR) 
        return QColor("#FF3B30");     // 红色 - I 帧
    if (nalu.type == NALUType::SPS || nalu.type == NALUType::PPS) 
        return QColor("#34C759");     // 绿色 - 参数集
    return QColor("#007AFF");        // 蓝色 - 其他（P/B帧）
}
```

### 健康状态渲染函数
```cpp
void paintFrameHealthRibbon(...)
{
    if (frameHealth == PacketSummary::CRITICAL || dataTimeout) {
        painter.fillRect(ribbonRect, QColor("#DC3545"));  // 红色
    } else if (frameHealth == PacketSummary::DAMAGED) {
        painter.fillRect(ribbonRect, QColor("#FD7E14"));  // 橙色
    } else {
        // HEALTHY - 显示绿色或默认颜色
        painter.fillRect(ribbonRect, QColor(...));
    }
}
```

## 相关代码位置

| 功能 | 文件 | 位置 |
|------|------|------|
| 帧颜色定义 | GopBarWidget.cpp | 32-37 |
| 帧标签映射 | GopBarWidget.cpp | 39-52 |
| 健康状态色 | GopBarWidget.cpp | 72-126 |
| 帧渲染逻辑 | GopBarWidget.cpp | 525-645 |
| 帧缓存更新 | GopBarWidget.cpp | 224-336 |

## 颜色设计理由

使用 Apple 官方配色（SF Symbols 配色系统）的原因：
- 🔴 Red (#FF3B30) - 用于关键帧，强调其重要性
- 🟢 Green (#34C759) - 用于参数集，表示辅助信息
- 🔵 Blue (#007AFF) - 用于通用帧，蓝色更中性
- 🟠 Orange (#FD7E14) - 用于部分损坏，表示警告
- 🔴 Red (#DC3545) - 用于完全丢失，表示错误

这种设计使得用户可以一眼识别出 GOP 结构和帧传输状态。
