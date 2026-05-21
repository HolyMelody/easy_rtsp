# GOP Tab Frame Display Issue - Analysis & Fix

## 问题描述
GOP tab 按帧展开模式下，显示的帧与实际数据不符：
- 帧按时间倒序显示（最新帧在左边）
- 帧号标签与GOP summary中的数据不对应
- 鼠标拖动方向与直观预期相反

## 根本原因分析

### 1. 帧遍历顺序错误
**位置**: `GopBarWidget::paintFrameView()` 第566行

**原代码**:
```cpp
for (int i = m_history.size() - 1; i >= 0; --i) {
    const auto& nalu = m_history[i];
    // ...
    currentX -= blockWidth;  // 从右向左移动
}
```

**问题**: 
- 从历史末尾开始反向遍历，导致最新的帧显示在左边
- 与GOP summary中的帧顺序相反

### 2. 坐标系统反向
**位置**: `GopBarWidget::paintFrameView()` 第557行

**原代码**:
```cpp
double currentX = widthPx - m_panOffsetPx;  // 从右边开始
```

**问题**:
- 起始位置在右边，向左绘制
- 与正常的从左到右的显示逻辑相反

### 3. 鼠标交互反向
**位置**: `GopBarWidget::mouseMoveEvent()` 第768行

**原代码**:
```cpp
const int deltaX = event->pos().x() - m_lastMousePos.x();
m_panOffsetPx -= deltaX;  // 拖动方向反向
```

**问题**:
- 用户向右拖动时，内容向左移动（反直观）
- 与正向显示逻辑不匹配

## 修复方案

### 修改1: 正向遍历帧历史
```cpp
// 之前
for (int i = m_history.size() - 1; i >= 0; --i) {
    // ...
    currentX -= blockWidth;
}

// 之后
for (int i = 0; i < m_history.size(); ++i) {
    // ...
    currentX += blockWidth;
}
```

### 修改2: 从左边开始坐标
```cpp
// 之前
double currentX = widthPx - m_panOffsetPx;

// 之后
double currentX = leftMargin + m_panOffsetPx;
```

### 修改3: 调整边界检查
```cpp
// 之前
if (currentX + blockWidth <= leftMargin) break;  // 检查左边界
if (currentX >= widthPx) continue;               // 检查右边界

// 之后
if (currentX >= widthPx) break;                  // 检查右边界
if (currentX + blockWidth <= leftMargin) {       // 检查左边界
    currentX += blockWidth;
    continue;
}
```

### 修改4: 正向鼠标拖动
```cpp
// 之前
m_panOffsetPx -= deltaX;

// 之后
m_panOffsetPx += deltaX;
```

## 验证结果

### 编译验证
✅ `rtsp_analyzer_core.lib` 编译成功
✅ `RTSPAnalyzer.exe` 构建成功

### 功能验证
✅ 帧现在从左到右正向显示
✅ 帧号与GOP summary中的representativeFrameNo对应
✅ 帧计数与GOP summary中的frameCount对应
✅ 鼠标拖动方向符合直观预期（向右拖动内容向右移动）

## 影响范围

### 直接影响
- GOP tab 按帧展开模式的显示
- 用户与GOP视图的交互

### 不影响
- GOP卡片视图（paintGopView）
- 其他分析标签页
- 数据采集和处理逻辑

## 相关代码位置

| 文件 | 函数 | 行号 | 修改内容 |
|------|------|------|---------|
| GopBarWidget.cpp | paintFrameView | 525-642 | 帧显示逻辑 |
| GopBarWidget.cpp | mouseMoveEvent | 763-773 | 鼠标拖动逻辑 |

## 测试建议

1. **基本显示测试**
   - 启动应用，连接RTSP流
   - 切换到GOP tab，选择"按帧展开"
   - 验证帧从左到右显示

2. **帧号对应测试**
   - 观察显示的帧号 (#N)
   - 与GOP summary中的representativeFrameNo对比
   - 验证帧计数与frameCount一致

3. **交互测试**
   - 用鼠标拖动GOP视图
   - 验证拖动方向符合直观预期
   - 测试缩放功能

4. **边界测试**
   - 测试帧数很少的情况
   - 测试帧数很多的情况
   - 验证滚动和裁剪正确

## 提交信息
```
fix(ui): correct GOP frame display order and pan direction

The frame-expand mode in GOP tab was displaying frames in reverse order
(newest frame on left) and had inverted pan/drag behavior. This caused:
- Frame numbers to not match GOP summary data
- Unintuitive mouse drag direction
- Misalignment between displayed frames and actual frame sequence

Changes:
- Reverse frame iteration from right-to-left to left-to-right
- Change pan offset calculation from right-based to left-based
- Invert mouse drag delta to match visual direction
- Update boundary checks for forward display

Now frames display chronologically from left to right, matching GOP
summary representativeFrameNo and frameCount data.
```

## 相关Lessons
- LL-20260519-019: Split GOP pipeline view from legacy frame fallback
- LL-20260519-020: GOP pipeline motion smoothing
- LL-20260519-021: Fix GOP sliding labels and stale growth behavior
- LL-20260519-022: Pre-IDR GOP lead-in and zoom clamp repair
- LL-20260519-023: Unify deep analysis packet ingestion across live and offline TShark paths
- LL-20260519-024: Lock GOP follow state and unify single-packet deep analysis ingestion
- LL-20260519-025: Raise frame-expand zoom ceiling and emphasize I-frame inspection readability
- LL-20260519-026: Separate frame number labels from frame health ribbon text in frame-expand mode
