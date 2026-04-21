# 性能边界与资源管理规范

## 文档版本
- **版本**: 1.0
- **创建日期**: 2026-04-21
- **状态**: 草案

---

## 1. 性能指标定义

### 1.1 单路播放性能指标

| 指标 | 目标值 | 测量方法 | 说明 |
|------|--------|---------|------|
| 内存占用 | < 300MB | 进程内存监控 | 包含FFmpeg缓冲、解码器、UI |
| CPU使用率 | < 20% | 进程CPU监控 | 单核占用率 |
| 解码延迟 | < 50ms | 时间戳差 | 从RTP包到解码帧 |
| 渲染延迟 | < 30ms | 帧显示时间 | 从解码帧到显示 |
| 总延迟 | < 100ms | 端到端测量 | RTP时间戳到显示 |

### 1.2 并发播放性能指标

| 指标 | 目标值 | 测量方法 | 说明 |
|------|--------|---------|------|
| 并发路数 | 5路 | 同时播放 | 典型监控场景 |
| 总内存占用 | < 2GB | 进程内存监控 | 5路并发 |
| 总CPU使用率 | < 80% | 进程CPU监控 | 多核利用率 |
| 帧率稳定性 | > 95% | FPS统计 | 每路流保持稳定 |

### 1.3 长时间运行指标

| 指标 | 目标值 | 测量方法 | 说明 |
|------|--------|---------|------|
| 运行时长 | 24小时 | 持续运行 | 压力测试 |
| 内存增长 | < 10MB/小时 | 内存趋势 | 无内存泄漏 |
| 句柄数 | 稳定 | 句柄监控 | 无句柄泄漏 |
| CPU稳定性 | 波动 < 10% | CPU趋势 | 无性能衰减 |

---

## 2. 资源管理策略

### 2.1 RAII资源管理

**原则**: 所有动态资源使用RAII（Resource Acquisition Is Initialization）模式管理

**实现**:
```cpp
// FFmpeg资源使用RAII
class FFmpegContextRAII {
public:
    FFmpegContextRAII() : m_context(nullptr) {}
    ~FFmpegContextRAII() {
        if (m_context) {
            avformat_close_input(&m_context);
        }
    }
    
    AVFormatContext* get() { return m_context; }
    
private:
    AVFormatContext* m_context;
};
```

**当前实现检查**:
- ✅ AVFormatContext: 在析构函数中释放
- ✅ AVPacket: 使用 `av_packet_free()` 释放
- ⚠️ 需要检查所有FFmpeg资源是否正确释放

### 2.2 对象池

**场景**: 高频分配释放的对象

**候选对象**:
- AVPacket（RTP包处理）
- QByteArray（数据缓冲）
- 解码帧缓冲

**实现建议**:
```cpp
template<typename T>
class ObjectPool {
public:
    T* acquire() {
        if (m_pool.isEmpty()) {
            return new T();
        }
        return m_pool.takeLast();
    }
    
    void release(T* obj) {
        obj->reset();  // 重置对象状态
        m_pool.append(obj);
    }
    
private:
    QVector<T*> m_pool;
};
```

### 2.3 资源回收策略

**超时清理**:
- 空闲连接超时：5分钟
- 缓冲区超时：1分钟
- 统计数据保留：会话期间

**引用计数**:
- 共享资源使用智能指针（`QSharedPointer`, `std::shared_ptr`）
- 避免悬空指针

**弱引用**:
- 观察者模式使用弱引用（`QWeakPointer`）
- 避免循环引用

---

## 3. 资源监控实现

### 3.1 内存监控

**实现位置**: `infrastructure/resource/MemoryMonitor.h/cpp`

**功能**:
- 定期查询进程内存占用
- 记录内存使用趋势
- 检测内存泄漏
- 超限时触发告警

**API设计**:
```cpp
class MemoryMonitor {
public:
    // 获取当前内存占用（MB）
    static qint64 getCurrentMemoryMB();
    
    // 获取内存使用趋势
    static QVector<qint64> getMemoryTrend(int minutes);
    
    // 检测内存泄漏
    static bool detectMemoryLeak(double thresholdMBPerHour);
    
    // 设置内存上限告警
    void setMemoryWarningLimit(qint64 limitMB);
    
signals:
    void memoryWarning(qint64 currentMB);
    void memoryLeakDetected(qint64 growthMBPerHour);
};
```

### 3.2 CPU监控

**实现位置**: `infrastructure/resource/CPUMonitor.h/cpp`

**功能**:
- 定期查询进程CPU使用率
- 记录CPU使用趋势
- 检测CPU过载
- 超限时触发降级策略

**API设计**:
```cpp
class CPUMonitor {
public:
    // 获取当前CPU使用率（0-100%）
    static double getCurrentCPUUsage();
    
    // 获取CPU使用趋势
    static QVector<double> getCPUTrend(int minutes);
    
    // 检测CPU过载
    static bool isOverloaded(double threshold = 80.0);
    
    // 设置CPU上限告警
    void setCPUWarningLimit(double limit);
    
signals:
    void cpuWarning(double currentUsage);
    void cpuOverloadDetected(double currentUsage);
};
```

### 3.3 句柄监控

**实现位置**: `infrastructure/resource/HandleMonitor.h/cpp`

**功能**:
- 定期查询进程句柄数
- 检测句柄泄漏
- 超限时触发告警

**平台差异**:
- Windows: 使用 `GetProcessHandleCount()`
- Linux: 使用 `/proc/[pid]/fd`

**API设计**:
```cpp
class HandleMonitor {
public:
    // 获取当前句柄数
    static qint64 getCurrentHandleCount();
    
    // 获取句柄数趋势
    static QVector<qint64> getHandleTrend(int minutes);
    
    // 检测句柄泄漏
    static bool detectHandleLeak(double thresholdPerHour);
    
signals:
    void handleWarning(qint64 currentCount);
    void handleLeakDetected(qint64 growthPerHour);
};
```

---

## 4. 降级策略

### 4.1 内存超限降级

**触发条件**: 内存占用 > 2GB

**降级策略**:
1. 停止最旧的RTSP连接
2. 清理统计数据缓存
3. 减少缓冲区大小
4. 降低帧率（如从30FPS降到15FPS）

**实现**:
```cpp
void RTSPAnalyzerThread::handleMemoryWarning(qint64 currentMB) {
    if (currentMB > 2000) {
        // 停止最旧的连接
        stopOldestConnection();
        
        // 清理缓存
        clearStatsCache();
        
        // 降低帧率
        reduceFrameRate();
    }
}
```

### 4.2 CPU过载降级

**触发条件**: CPU使用率 > 80%

**降级策略**:
1. 降低解码质量（跳帧）
2. 减少统计频率
3. 暂停非关键功能

**实现**:
```cpp
void RTSPAnalyzerThread::handleCPUOverload(double currentUsage) {
    if (currentUsage > 80.0) {
        // 跳帧解码
        m_skipFrameCount = 2;  // 每2帧解码1帧
        
        // 减少统计频率
        m_statsUpdateInterval = 200;  // 从100包改为200包
    }
}
```

### 4.3 网络拥塞降级

**触发条件**: 丢包率 > 10%

**降级策略**:
1. 切换到TCP传输（重传）
2. 降低码率
3. 降低分辨率

**实现**:
```cpp
void RTSPAnalyzerThread::handleNetworkCongestion(double lossRate) {
    if (lossRate > 10.0) {
        // 切换到TCP
        switchToTCPTransport();
        
        // 降低码率
        reduceBitrate();
        
        // 降低分辨率
        reduceResolution();
    }
}
```

---

## 5. 资源泄漏检测

### 5.1 Valgrind检测

**工具**: Valgrind (Linux) 或 Dr. Memory (Windows)

**测试场景**:
- 启停100次
- 并发播放5路流
- 长时间运行1小时

**检测命令**:
```bash
# Linux
valgrind --leak-check=full --show-leak-kinds=all --track-origins=yes ./RTSPAnalyzer

# Windows
drmemory -- ./RTSPAnalyzer.exe
```

**预期结果**:
- 无内存泄漏
- 无无效内存访问
- 无未初始化内存使用

### 5.2 句柄泄漏检测

**工具**: Windows Handle Monitor 或 `lsof` (Linux)

**测试场景**:
- 长时间运行1小时
- 频繁启停连接

**检测命令**:
```bash
# Linux
watch -n 1 'lsof -p <pid> | wc -l'

# Windows
handle -p <pid>
```

**预期结果**:
- 句柄数稳定
- 无持续增长

### 5.3 自动化检测

**实现位置**: `infrastructure/resource/LeakDetector.h/cpp`

**功能**:
- 定期检查内存、句柄、文件描述符
- 自动记录趋势
- 超过阈值时告警

**API设计**:
```cpp
class LeakDetector {
public:
    void startMonitoring(int intervalSeconds = 60);
    void stopMonitoring();
    
    // 检查内存泄漏
    bool checkMemoryLeak();
    
    // 检查句柄泄漏
    bool checkHandleLeak();
    
    // 生成泄漏报告
    QString generateLeakReport();
    
signals:
    void leakDetected(const QString& type, double growthRate);
};
```

---

## 6. 性能基准测试

### 6.1 单路性能基准

**测试脚本**:
```python
import time
import psutil

def test_single_stream():
    process = psutil.Process(pid)
    
    # 记录初始状态
    initial_mem = process.memory_info().rss / 1024 / 1024
    initial_cpu = process.cpu_percent()
    
    # 播放10分钟
    start_time = time.time()
    while time.time() - start_time < 600:
        current_mem = process.memory_info().rss / 1024 / 1024
        current_cpu = process.cpu_percent()
        
        # 检查指标
        assert current_mem < 300, f"Memory exceeded: {current_mem}MB"
        assert current_cpu < 20, f"CPU exceeded: {current_cpu}%"
        
        time.sleep(10)
```

**验收标准**:
- 内存 < 300MB
- CPU < 20%
- 无崩溃

### 6.2 并发性能基准

**测试脚本**:
```python
def test_concurrent_streams():
    process = psutil.Process(pid)
    
    # 启动5路流
    start_streams(5)
    
    # 运行30分钟
    start_time = time.time()
    while time.time() - start_time < 1800:
        current_mem = process.memory_info().rss / 1024 / 1024
        current_cpu = process.cpu_percent()
        
        # 检查指标
        assert current_mem < 2000, f"Memory exceeded: {current_mem}MB"
        assert current_cpu < 80, f"CPU exceeded: {current_cpu}%"
        
        time.sleep(10)
```

**验收标准**:
- 内存 < 2GB
- CPU < 80%
- 5路流稳定播放

### 6.3 长时间运行基准

**测试脚本**:
```python
def test_long_running():
    process = psutil.Process(pid)
    
    mem_history = []
    handle_history = []
    
    # 运行24小时
    start_time = time.time()
    while time.time() - start_time < 86400:
        current_mem = process.memory_info().rss / 1024 / 1024
        current_handles = len(process.open_files())
        
        mem_history.append(current_mem)
        handle_history.append(current_handles)
        
        time.sleep(300)  # 每5分钟检查一次
    
    # 分析趋势
    mem_growth = (mem_history[-1] - mem_history[0]) / 24
    handle_growth = (handle_history[-1] - handle_history[0]) / 24
    
    assert mem_growth < 10, f"Memory leak detected: {mem_growth}MB/hour"
    assert handle_growth < 5, f"Handle leak detected: {handle_growth}/hour"
```

**验收标准**:
- 内存增长 < 10MB/小时
- 句柄增长 < 5/小时
- 无崩溃

---

## 7. 实现检查清单

### 7.1 RAII资源管理

- [ ] 所有FFmpeg资源使用RAII管理
- [ ] 所有动态内存使用智能指针
- [ ] 所有文件句柄使用RAII管理
- [ ] 所有网络套接字使用RAII管理

### 7.2 资源监控

- [ ] 实现内存监控（MemoryMonitor）
- [ ] 实现CPU监控（CPUMonitor）
- [ ] 实现句柄监控（HandleMonitor）
- [ ] 实现泄漏检测器（LeakDetector）

### 7.3 降级策略

- [ ] 实现内存超限降级
- [ ] 实现CPU过载降级
- [ ] 实现网络拥塞降级
- [ ] 实现资源回收策略

### 7.4 性能测试

- [ ] 通过Valgrind内存检测
- [ ] 通过句柄泄漏检测
- [ ] 通过单路性能基准
- [ ] 通过并发性能基准
- [ ] 通过长时间运行基准

---

## 8. 当前实现状态

### 8.1 已实现 ✅

- RTSPAnalyzerThread析构函数释放FFmpeg资源
- RTP/RTCP包使用QByteArray自动管理
- 信号槽通信（线程安全）

### 8.8 待实现 ⚠️

- MemoryMonitor
- CPUMonitor
- HandleMonitor
- LeakDetector
- 对象池
- 降级策略
- 性能基准测试脚本

---

## 9. 下一步行动

### 短期（1周）
1. 实现MemoryMonitor
2. 实现CPUMonitor
3. 添加资源监控到RTSPAnalyzerThread

### 中期（2周）
1. 实现HandleMonitor
2. 实现LeakDetector
3. 实现降级策略

### 长期（1个月）
1. 编写性能基准测试脚本
2. 进行24小时压力测试
3. 优化性能瓶颈

---

**文档结束**
