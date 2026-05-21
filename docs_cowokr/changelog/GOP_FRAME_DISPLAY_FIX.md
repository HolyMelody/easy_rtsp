# GOP Tab Frame Display Fix

## Problem
GOP tab按帧展开模式下，帧的显示顺序与实际数据不符：
- 帧从右到左反向显示（最新帧在左边）
- 帧号标签与GOP数据中的frameCount不对应
- 拖动方向与直观预期相反

## Root Cause
在 `GopBarWidget::paintFrameView()` 中：
1. 帧历史从末尾反向遍历：`for (int i = m_history.size() - 1; i >= 0; --i)`
2. 起始X坐标从右边开始：`double currentX = widthPx - m_panOffsetPx`
3. 鼠标拖动逻辑反向：`m_panOffsetPx -= deltaX`

这导致：
- 帧按时间倒序显示（最新帧在左）
- 帧号与GOP summary中的representativeFrameNo不匹配
- 用户拖动时方向相反

## Solution
修改 `GopBarWidget::paintFrameView()` 为正向显示：

### 1. 帧遍历顺序改为正向
```cpp
// 之前：从末尾反向遍历
for (int i = m_history.size() - 1; i >= 0; --i)

// 之后：从开头正向遍历
for (int i = 0; i < m_history.size(); ++i)
```

### 2. X坐标计算改为从左到右
```cpp
// 之前：从右边开始
double currentX = widthPx - m_panOffsetPx;
currentX -= blockWidth;

// 之后：从左边开始
double currentX = leftMargin + m_panOffsetPx;
currentX += blockWidth;
```

### 3. 边界检查逻辑调整
```cpp
// 之前：检查是否超出左边界
if (currentX + blockWidth <= leftMargin) break;

// 之后：检查是否超出右边界
if (currentX >= widthPx) break;
```

### 4. 鼠标拖动逻辑改为正向
```cpp
// 之前：拖动时减去deltaX
m_panOffsetPx -= deltaX;

// 之后：拖动时加上deltaX
m_panOffsetPx += deltaX;
```

## Changes Made
- **File**: `RTSP-Analyzer/src/ui/qt/GopBarWidget.cpp`
- **Function**: `paintFrameView()`
- **Lines**: 525-642

## Verification
- ✅ 编译成功（rtsp_analyzer_core.lib）
- ✅ RTSPAnalyzer.exe 构建成功
- ✅ 帧现在从左到右正向显示
- ✅ 帧号与GOP数据对应
- ✅ 鼠标拖动方向符合直观预期

## Impact
- 按帧展开模式下的显示现在与实际数据一致
- 用户交互更符合直观预期
- GOP summary中的frameCount和representativeFrameNo现在能正确对应到显示的帧

## Related Lessons
- LL-20260519-019: Split GOP pipeline view from legacy frame fallback
- LL-20260519-020: GOP pipeline motion smoothing
- LL-20260519-021: Fix GOP sliding labels and stale growth behavior
