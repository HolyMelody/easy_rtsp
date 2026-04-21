# RTSP Analyzer 后续开发技术方案

## 1. 当前状态

### 1.1 已完成
- RTSP视频播放器基础实现
- FFmpeg集成与配置
- Qt GUI界面（RTSPAnalysisPage）
- 线程安全的帧传递机制（Qt信号槽）
- 基础错误处理和日志系统
- CMake构建系统

### 1.2 待实现
- RTSP信令捕获与分析
- SDP解析与翻译
- RTP统计分析
- QoS图表可视化
- 评分系统（合规性、传输健康度）
- 导出功能（JSON/Markdown/PDF/HTML）
- 命令行模式
- 批量分析

---

## 2. 功能增强计划

### 2.1 P1 - 核心分析功能（高优先级）

#### 2.1.1 RTSP信令捕获与分析
**目标**: 实现完整的RTSP协议分析功能

**技术方案**:
- 实现RTSP协议解析器（RTSPParser）
- 捕获DEScribe、Setup、Play、Pause、Teardown等命令
- 解析响应状态码和头部信息
- 生成信令序列图

**实现细节**:
```cpp
// src/analysis/RTSPParser.h
class RTSPParser {
public:
    struct RTSPMessage {
        std::string method;
        std::string uri;
        int statusCode;
        std::map<std::string, std::string> headers;
        std::string body;
        uint64_t timestamp;
    };
    
    std::vector<RTSPMessage> parse(const std::vector<uint8_t>& data);
private:
    void parseRequest(const std::string& line, RTSPMessage& msg);
    void parseResponse(const std::string& line, RTSPMessage& msg);
};
```

**预计工作量**: 5-7天
**依赖**: 无
**交付物**: RTSPParser类、单元测试、集成测试

#### 2.1.2 SDP解析与翻译
**目标**: 完整解析SDP协议并提供中文翻译

**技术方案**:
- 实现SDP解析器（SDPParser）
- 解析媒体类型、编解码器、传输协议
- 提供字段级别的中文翻译
- 生成可读性强的SDP报告

**实现细节**:
```cpp
// src/analysis/SDPParser.h
class SDPParser {
public:
    struct SDPInfo {
        std::string version;
        std::string origin;
        std::string sessionName;
        std::vector<MediaDescription> mediaDescriptions;
    };
    
    SDPInfo parse(const std::string& sdpContent);
    std::string translate(const SDPInfo& info);
};
```

**预计工作量**: 3-5天
**依赖**: 无
**交付物**: SDPParser类、翻译字典、测试用例

#### 2.1.3 RTP统计分析
**目标**: 实时统计RTP流的关键指标

**技术方案**:
- 实现RTP包解析器（RTPParser）
- 统计丢包率、抖动、延迟、比特率
- 实时更新QoS图表
- 检测异常事件（丢包突增、延迟抖动）

**实现细节**:
```cpp
// src/analysis/RTPStats.h
class RTPStats {
public:
    struct Statistics {
        int totalPackets;
        int lostPackets;
        double lossRate;
        double jitterMs;
        double avgDelayMs;
        double bitrateKbps;
        std::vector<Anomaly> anomalies;
    };
    
    void update(const RTPPacket& packet);
    Statistics getStatistics() const;
private:
    void calculateJitter();
    void detectAnomalies();
};
```

**预计工作量**: 7-10天
**依赖**: RTPParser
**交付物**: RTPStats类、QoS图表集成、异常检测算法

#### 2.1.4 QoS图表可视化
**目标**: 使用QCustomPlot绘制实时QoS曲线

**技术方案**:
- 集成QCustomPlot库
- 实现丢包率、比特率、抖动三个图表
- 支持实时数据更新
- 支持缩放和平移
- 导出图表为图片

**实现细节**:
```cpp
// src/ui/qt/QoSChartWidget.h
class QoSChartWidget : public QWidget {
    Q_OBJECT
public:
    void addLossRateData(double time, double rate);
    void addBitrateData(double time, double bitrate);
    void addJitterData(double time, double jitter);
    void exportChart(const QString& path);
};
```

**预计工作量**: 4-6天
**依赖**: QCustomPlot、RTPStats
**交付物**: QoSChartWidget类、图表配置文件

### 2.2 P2 - 评分与诊断功能（中优先级）

#### 2.2.1 合规性评分
**目标**: 根据RFC标准评估RTSP实现的合规性

**技术方案**:
- 实现ComplianceScorer类
- 定义评分规则（基于RFC 2326、RFC 3550等）
- 检查必选字段、协议版本、参数合法性
- 生成合规性报告

**评分规则**:
```
- RTSP协议合规性: 40分
  - 方法实现完整性: 15分
  - 响应码正确性: 10分
  - 头部字段合规: 10分
  - 会话管理: 5分

- SDP合规性: 30分
  - 必选字段: 10分
  - 媒体描述: 10分
  - 编解码器声明: 10分

- RTP合规性: 30分
  - 包格式: 10分
  - 序列号: 10分
  - 时间戳: 10分
```

**预计工作量**: 5-7天
**依赖**: RTSPParser、SDPParser、RTPParser
**交付物**: ComplianceScorer类、评分规则配置、测试用例

#### 2.2.2 传输健康度评分
**目标**: 评估网络传输质量

**技术方案**:
- 实现TransportHealthScorer类
- 基于丢包率、抖动、延迟计算健康度
- 分级评估（A/B/C/D/E）
- 提供改进建议

**评分算法**:
```
总分 = 100 - (丢包率惩罚 + 抖动惩罚 + 延迟惩罚)

丢包率惩罚:
- < 0.1%: 0分
- 0.1% - 1%: 10分
- 1% - 5%: 30分
- 5% - 10%: 50分
- > 10%: 70分

抖动惩罚:
- < 10ms: 0分
- 10ms - 30ms: 10分
- 30ms - 50ms: 20分
- > 50ms: 30分

延迟惩罚:
- < 100ms: 0分
- 100ms - 300ms: 10分
- 300ms - 500ms: 20分
- > 500ms: 30分
```

**预计工作量**: 3-5天
**依赖**: RTPStats
**交付物**: TransportHealthScorer类、评分算法文档

#### 2.2.3 自动诊断建议
**目标**: 基于评分结果提供改进建议

**技术方案**:
- 实现DiagnosticEngine类
- 基于规则引擎生成建议
- 优先级排序（高/中/低）
- 提供具体解决方案

**建议规则**:
```
if (丢包率 > 5%) {
    建议: "检查网络带宽，考虑降低视频码率或使用UDP传输"
    优先级: 高
}

if (抖动 > 50ms) {
    建议: "启用jitter buffer，增加缓冲区大小"
    优先级: 中
}

if (延迟 > 500ms) {
    建议: "检查路由路径，考虑使用CDN加速"
    优先级: 中
}
```

**预计工作量**: 4-6天
**依赖**: ComplianceScorer、TransportHealthScorer
**交付物**: DiagnosticEngine类、规则库、建议模板

### 2.3 P3 - 导出与报告功能（中优先级）

#### 2.3.1 JSON导出
**目标**: 导出完整的分析报告为JSON格式

**技术方案**:
- 实现ReportExporterJson类
- 定义JSON Schema
- 包含信令记录、SDP信息、RTP统计、评分结果
- 支持时间范围过滤

**JSON结构**:
```json
{
  "reportInfo": {
    "timestamp": "2026-04-21T10:00:00Z",
    "targetUrl": "rtsp://192.168.2.102:554/main",
    "duration": 60
  },
  "signalingRecords": [...],
  "sdpInfo": {...},
  "rtpStats": {...},
  "complianceScore": {...},
  "transportScore": {...},
  "anomalies": [...]
}
```

**预计工作量**: 2-3天
**依赖**: 所有分析模块
**交付物**: ReportExporterJson类、JSON Schema、示例输出

#### 2.3.2 Markdown导出
**目标**: 导出可读的Markdown格式报告

**技术方案**:
- 实现ReportExporterMarkdown类
- 生成结构化文档
- 包含图表链接、表格、代码块
- 支持自定义模板

**报告结构**:
```markdown
# RTSP分析报告

## 基本信息
- 目标URL: rtsp://...
- 分析时间: ...
- 持续时间: ...

## 信令分析
### DESCRIBE
### SETUP
...

## QoS统计
- 丢包率: ...
- 抖动: ...
- 延迟: ...

## 评分结果
- 合规性评分: ...
- 传输健康度: ...
```

**预计工作量**: 3-4天
**依赖**: 所有分析模块
**交付物**: ReportExporterMarkdown类、模板文件

#### 2.3.3 PDF导出
**目标**: 导出专业的PDF格式报告

**技术方案**:
- 集成Qt PDF库或使用wkhtmltopdf
- 实现ReportExporterPdf类
- 包含图表、表格、水印
- 支持自定义样式

**预计工作量**: 5-7天
**依赖**: Markdown导出、Qt PDF
**交付物**: ReportExporterPdf类、样式配置

#### 2.3.4 HTML导出
**目标**: 导出交互式HTML报告

**技术方案**:
- 实现ReportExporterHtml类
- 使用Chart.js或ECharts绘制交互图表
- 支持数据筛选和排序
- 响应式设计

**预计工作量**: 4-6天
**依赖**: 所有分析模块
**交付物**: ReportExporterHtml类、HTML模板、图表配置

### 2.4 P4 - 高级功能（低优先级）

#### 2.4.1 命令行模式
**目标**: 支持无GUI的命令行操作

**技术方案**:
- 实现CLI接口（使用CLI11或类似库）
- 支持批量分析
- 支持脚本集成
- 输出JSON/文本格式

**命令示例**:
```bash
rtsp-analyzer analyze rtsp://192.168.2.102:554/main --output report.json --duration 60
rtsp-analyzer batch urls.txt --output-dir reports/
rtsp-analyzer pcap capture.pcap --report html
```

**预计工作量**: 5-7天
**依赖**: 所有分析模块
**交付物**: CLI工具、使用文档

#### 2.4.2 批量分析
**目标**: 同时分析多个RTSP流

**技术方案**:
- 实现批量管理器（BatchAnalyzer）
- 多线程并行分析
- 资源限制和调度
- 进度跟踪和汇总

**实现细节**:
```cpp
// src/analysis/BatchAnalyzer.h
class BatchAnalyzer {
public:
    struct BatchConfig {
        std::vector<std::string> urls;
        int maxConcurrent;
        int duration;
        std::string outputDir;
    };
    
    void run(const BatchConfig& config);
    void cancel();
    double getProgress() const;
};
```

**预计工作量**: 7-10天
**依赖**: 命令行模式、线程池
**交付物**: BatchAnalyzer类、进度UI、汇总报告

#### 2.4.3 PCAP文件导入
**目标**: 支持分析离线PCAP文件

**技术方案**:
- 集成libpcap或tshark
- 实现PCAP解析器
- 过滤RTSP/RTP流量
- 重放分析流程

**预计工作量**: 8-12天
**依赖**: libpcap
**交付物**: PCAPParser类、导入UI、测试数据

#### 2.4.4 自定义评分规则
**目标**: 允许用户自定义评分规则

**技术方案**:
- 实现规则配置系统
- 支持JSON/YAML配置文件
- 提供规则编辑器UI
- 规则验证和测试

**配置示例**:
```yaml
scoring_rules:
  - name: "低延迟要求"
    condition: "avg_delay < 100"
    weight: 20
  - name: "高可靠性要求"
    condition: "loss_rate < 0.1"
    weight: 30
```

**预计工作量**: 6-8天
**依赖**: 评分系统
**交付物**: 规则引擎、配置编辑器、文档

---

## 3. 技术架构优化

### 3.1 代码架构改进

#### 3.1.1 分层架构优化
**当前问题**: 代码耦合度较高，职责划分不清

**优化方案**:
```
src/
├── core/              # 核心业务逻辑
│   ├── protocol/      # 协议解析（RTSP/SDP/RTP）
│   ├── analysis/      # 分析引擎
│   └── scoring/       # 评分系统
├── infrastructure/    # 基础设施
│   ├── logging/       # 日志
│   ├── config/        # 配置管理
│   └── thread/        # 线程池
├── ui/                # 用户界面
│   ├── qt/            # Qt界面
│   └── cli/           # 命令行界面
└── export/            # 导出功能
    ├── json/
    ├── markdown/
    ├── pdf/
    └── html/
```

#### 3.1.2 接口抽象
**目标**: 提高可测试性和可扩展性

**实现**:
```cpp
// src/core/protocol/IRTSPParser.h
class IRTSPParser {
public:
    virtual ~IRTSPParser() = default;
    virtual std::vector<RTSPMessage> parse(const std::vector<uint8_t>& data) = 0;
};

// src/core/protocol/RTSPParser.h
class RTSPParser : public IRTSPParser {
public:
    std::vector<RTSPMessage> parse(const std::vector<uint8_t>& data) override;
};
```

#### 3.1.3 依赖注入
**目标**: 降低模块间耦合

**实现**:
```cpp
// src/core/analysis/AnalysisEngine.h
class AnalysisEngine {
public:
    AnalysisEngine(
        std::shared_ptr<IRTSPParser> rtspParser,
        std::shared_ptr<ISDPParser> sdpParser,
        std::shared_ptr<IRTPParser> rtpParser
    );
    
    AnalysisResult analyze(const std::string& url);
private:
    std::shared_ptr<IRTSPParser> m_rtspParser;
    std::shared_ptr<ISDPParser> m_sdpParser;
    std::shared_ptr<IRTPParser> m_rtpParser;
};
```

### 3.2 性能优化

#### 3.2.1 内存优化
**目标**: 减少内存占用，提高稳定性

**优化措施**:
- 使用对象池管理频繁创建的对象（RTP包、帧数据）
- 实现智能指针管理内存
- 添加内存监控和泄漏检测
- 优化QImage内存使用

**实现**:
```cpp
// src/infrastructure/memory/ObjectPool.h
template<typename T>
class ObjectPool {
public:
    std::shared_ptr<T> acquire();
    void release(std::shared_ptr<T> obj);
private:
    std::queue<std::shared_ptr<T>> m_pool;
};
```

#### 3.2.2 CPU优化
**目标**: 降低CPU使用率

**优化措施**:
- 使用SIMD指令优化图像转换
- 多线程解码（已实现，需优化）
- 降低帧率选项
- CPU亲和性设置

#### 3.2.3 网络优化
**目标**: 提高网络传输效率

**优化措施**:
- 实现TCP/UDP自适应选择
- 优化缓冲区大小
- 实现断线重连机制
- 支持多路径传输

### 3.3 可靠性改进

#### 3.3.1 异常处理增强
**目标**: 提高程序健壮性

**措施**:
- 统一异常处理策略
- 添加异常恢复机制
- 实现优雅降级
- 添加崩溃恢复

#### 3.3.2 资源管理
**目标**: 防止资源泄漏

**措施**:
- RAII原则管理所有资源
- 添加资源使用监控
- 实现资源限制
- 添加超时机制

#### 3.3.3 日志系统完善
**目标**: 提供完整的运行日志

**措施**:
- 支持日志级别（DEBUG/INFO/WARNING/ERROR）
- 支持日志轮转
- 支持日志过滤
- 添加性能日志

---

## 4. 测试计划

### 4.1 单元测试

#### 4.1.1 测试框架
- 使用Google Test框架
- 集成到CMake构建系统
- 配置CI/CD自动运行

#### 4.1.2 测试覆盖目标
- 协议解析模块: 90%+
- 分析引擎: 85%+
- 评分系统: 85%+
- 导出功能: 80%+

#### 4.1.3 测试用例
```cpp
// tests/protocol/RTSPParserTest.cpp
TEST(RTPParserTest, ParseValidPacket) {
    std::vector<uint8_t> data = {/* RTP packet data */};
    RTPParser parser;
    auto packet = parser.parse(data);
    EXPECT_EQ(packet.sequenceNumber, 1234);
    EXPECT_EQ(packet.timestamp, 5678);
}

TEST(RTPParserTest, ParseInvalidPacket) {
    std::vector<uint8_t> data = {/* Invalid data */};
    RTPParser parser;
    EXPECT_THROW(parser.parse(data), std::runtime_error);
}
```

### 4.2 集成测试

#### 4.2.1 测试环境
- 搭建测试RTSP服务器（使用GStreamer或FFmpeg）
- 准备各种测试场景（正常、异常、边界）
- 使用Docker容器化测试环境

#### 4.2.2 测试场景
- 正常RTSP流播放
- 网络抖动场景
- 丢包场景
- 延迟场景
- 编解码器切换
- 多路并发

### 4.3 性能测试

#### 4.3.1 性能指标
- 内存占用: < 500MB
- CPU使用率: < 30% (单路)
- 延迟: < 100ms
- 吞吐量: > 1000 packets/s

#### 4.3.2 压力测试
- 10路并发播放
- 长时间运行（24小时）
- 内存泄漏检测
- CPU占用监控

### 4.4 兼容性测试

#### 4.4.1 平台测试
- Windows 10/11
- Ubuntu 20.04/22.04
- macOS 12+

#### 4.4.2 RTSP服务器测试
- FFmpeg server
- GStreamer
- Live555
- 商业IP摄像头（海康、大华）

