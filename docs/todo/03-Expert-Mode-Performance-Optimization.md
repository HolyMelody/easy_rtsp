# 专家看板性能优化：低风险实施方案（权威版本）

- **风险最低**：优先做可回滚、低耦合、局部改动。
- **不影响其他功能**：避免一次性大重构；对外接口保持兼容。
- **反复报错可自证**：每阶段都有可量化验收标准，并配套自动化回归与压力验证。
- **后台静默**：窗口不可见时自动进入低开销模式，回到前台自动恢复。

---

## 总体原则（必须遵守）

1. **先测量后优化**：任何"效果提升"必须可量化（基线/对比/复现步骤）。
2. **每一步可回滚**：所有行为变化都必须可通过开关快速关闭（运行期命令行参数）。
3. **保持接口稳定**：数据采集层/解析层对外信号尽量不改签名；必要变更用适配层兼容。
4. **避免重构牵一发动全身**：优先解决"UI 更新频率"和"视图组件选择"这两类高收益瓶颈。
5. **后台即静默**：窗口最小化/被遮挡时，UI 刷新与实时计算必须降频或暂停，回到前台自动恢复。

---

## 项目现状（已在代码库中核实）

### 1) 日志入口

- **Qt 日志链路（权威路径）**：`src/main.cpp` 通过 `qInstallMessageHandler(customMessageHandler)` 接管 `qDebug/qWarning/...`，写入 `rtsp_analyzer.log`。
- **备用文件日志（非主路径）**：`src/infrastructure/logging/FileLogger.h` 提供 `LOG/LOG_INFO/LOG_WARNING/LOG_ERROR` 宏，写入 `rtsp_analyzer_debug.log`。

**统一口径**：性能优化相关日志一律用 `qDebug()` + `[PERF]` 前缀（必然进入 `rtsp_analyzer.log`，与现有代码风格一致）。仅当需要独立 debug 文件时才用 `LOG_*` 宏，不混用。

### 2) 配置读取入口（当前缺失，需补最小实现）

- 代码库中**未找到** `QSettings(...)` 的实际使用点。
- 当前唯一运行期参数入口是 `src/main.cpp` 的 `QCommandLineParser`（目前只支持 `--url`）。

**方案：命令行 + App Property（不新增模块）**

在 `src/main.cpp` 中：
1. 增加命令行参数（见下方清单）。
2. `parser.process(app)` 后，把解析结果写入 `QCoreApplication::setProperty()`。
3. 其他模块通过 `qApp->property("...")` 读取。

#### 2.1 命令行参数清单

| 参数名 | 类型 | 默认值 | 说明 |
| :--- | :--- | :--- | :--- |
| `--expert-batch-enabled` | bool | `true` | 批处理开关 |
| `--expert-batch-interval-ms` | int | `80` | 批处理 flush 间隔（毫秒） |
| `--expert-batch-max-pending` | int | `20000` | pending 缓冲上限（条） |
| `--expert-batch-drop-policy` | string | `drop_oldest` | 溢出丢弃策略：`drop_oldest` / `drop_newest` |
| `--expert-model-enabled` | bool | `false` | 新 Model/View 开关（阶段 2） |
| `--expert-anomaly-enabled` | bool | `false` | 异常检测开关（阶段 2） |
| `--expert-anomaly-reorder-window` | int | `0` | 乱序容忍窗口（阶段 2） |
| `--expert-silent-enabled` | bool | `true` | 后台静默模式开关（阶段 1） |
| `--expert-silent-flush-interval-ms` | int | `1000` | 静默模式下 flush 间隔（毫秒） |

#### 2.2 App Property Key 清单

| Key | 类型 | 读取方式 |
| :--- | :--- | :--- |
| `expert.batch.enabled` | bool | `qApp->property("expert.batch.enabled").toBool()` |
| `expert.batch.interval_ms` | int | `qApp->property("expert.batch.interval_ms").toInt()` |
| `expert.batch.max_pending_packets` | int | `qApp->property("expert.batch.max_pending_packets").toInt()` |
| `expert.batch.drop_policy` | QString | `qApp->property("expert.batch.drop_policy").toString()` |
| `expert.model.enabled` | bool | `qApp->property("expert.model.enabled").toBool()` |
| `expert.anomaly.enabled` | bool | `qApp->property("expert.anomaly.enabled").toBool()` |
| `expert.anomaly.reorder_window` | int | `qApp->property("expert.anomaly.reorder_window").toInt()` |
| `expert.silent.enabled` | bool | `qApp->property("expert.silent.enabled").toBool()` |
| `expert.silent.flush_interval_ms` | int | `qApp->property("expert.silent.flush_interval_ms").toInt()` |

#### 2.3 必须补的类型注册（否则 QueuedConnection 会崩）

在 `main()` 内现有 `qRegisterMetaType<...>()` 列表之后，紧挨着追加：

```cpp
qRegisterMetaType<nccs::TSharkPacket>("nccs::TSharkPacket");
qRegisterMetaType<QVector<nccs::TSharkPacket>>("QVector<nccs::TSharkPacket>");
```

---

## 阶段 0：基线与观测（难度：★☆☆☆☆）

**目标**：建立可复现的性能与稳定性基线。

### 0.1 固定测试场景
- **场景 A（实时流）**：固定 RTSP URL + 5 分钟。
- **场景 B（回放）**：固定 pcap 文件（仓库外测试资源目录）。

### 0.2 指标采集（最少集合）
- **UI 更新频率**：每秒数据批次数。
- **事件堆积**：UI 线程队列是否持续积压。
- **资源占用**：CPU、内存峰值、5 分钟增长量。
- **卡顿信号**：滚动/点击响应时间最大值。

### 0.3 日志格式（统一，便于脚本抓取）
- 批处理 flush：`[PERF][P1] flush batchSize=%1 pending=%2 drop=%3 intervalMs=%4`
- UI 消费耗时：`[PERF][UI] consume batchSize=%1 costMs=%2 queueDelayMs=%3`
- Model 插入/删除：`[PERF][MODEL] insert rows=%1 total=%2 costMs=%3`
- 静默模式切换：`[PERF][SILENT] enter` / `[PERF][SILENT] exit`

时间统计统一用 `QElapsedTimer`；热路径降采样打印。

### 0.4 日志落点
- 批处理/背压：`src/infrastructure/network/TSharkProcess.cpp`
- UI 消费/静默切换：`src/ui/qt/RTSPAnalysisPage.cpp`
- Model 操作：阶段 2 新增的 `TSharkPacketModel` 文件
- 落盘：`src/main.cpp` → `rtsp_analyzer.log`（无需改动）

---

## 阶段 1：性能急救 + 后台静默（难度：★☆☆☆☆）

**目标**：在不改变现有 UI 功能行为的前提下，先止住卡顿；窗口不可见时自动降频。

### 1.1 批量信号发射（TSharkProcess 优化）

#### 1.1.1 改动文件
- `src/infrastructure/network/TSharkProcess.h`
- `src/infrastructure/network/TSharkProcess.cpp`

#### 1.1.2 TSharkProcess.h 改动清单

1. 新增 include：`#include <QTimer>`、`#include <QMutex>`。
2. signals 新增：`void packetsReceivedBatch(const QVector<TSharkPacket>& packets);`
3. 保留现有 `packetReceived(const TSharkPacket&)` 不动（兼容旧 UI）。
4. private 新增成员（**统一命名，不歧义**）：
   - `QVector<TSharkPacket> m_pendingPackets;`
   - `QMutex m_pendingMutex;`
   - `QTimer m_batchTimer;`
   - `quint64 m_dropCount = 0;`
5. private 新增函数：`void flushPending();`
6. public 新增：`void setBatchInterval(int ms);`（供静默模式动态调整间隔）

#### 1.1.3 TSharkProcess.cpp 改动清单

4. **构造函数**：
   - interval 从 `qApp->property("expert.batch.interval_ms")` 读取，失败用默认 80。
   - `m_batchTimer.setTimerType(Qt::CoarseTimer)`。
   - `connect(&m_batchTimer, &QTimer::timeout, this, [this](){ flushPending(); });`
   - 若 `expert.batch.enabled=true`，`m_batchTimer.start()`。

5. **flushPending()**（核心）：
   ```cpp
   void TSharkProcess::flushPending() {
       QVector<TSharkPacket> batch;
       {
           QMutexLocker locker(&m_pendingMutex);
           batch.swap(m_pendingPackets);  // 锁内交换，锁外发信号
       }
       if (!batch.isEmpty()) {
           emit packetsReceivedBatch(batch);
       }
       // 降采样日志（例如每 10 次打印一次，或每秒一次）
       qDebug() << "[PERF][P1] flush batchSize=" << batch.size()
                << "drop=" << m_dropCount;
   }
   ```

6. **setBatchInterval(int ms)**：
   ```cpp
   void TSharkProcess::setBatchInterval(int ms) {
       m_batchTimer.setInterval(ms);
   }
   ```

7. **onReadyReadStandardOutput() live 分支**（修改现有代码）：
   - 解析出 `pkt` 后：
     - 若 `expert.batch.enabled=false`：保持原行为 `emit packetReceived(pkt)`。
     - 若开启：
       ```cpp
       {
           QMutexLocker locker(&m_pendingMutex);
           m_pendingPackets.append(pkt);
           int maxPending = qApp->property("expert.batch.max_pending_packets").toInt();
           if (maxPending <= 0) maxPending = 20000;
           while (m_pendingPackets.size() > maxPending) {
               m_pendingPackets.removeFirst();
               ++m_dropCount;
           }
       }
       // 不再 emit packetReceived(pkt)
       ```
   - 解析失败/异常仍用原 `qDebug()` 打印。

8. **Offline pcap 路径**：`onProcessFinished()` 的 `emit analysisFinished(packets)` 不改（风险低）。

#### 1.1.4 UI 消费侧改动

**改动文件**：`src/ui/qt/RTSPAnalysisPage.h` / `src/ui/qt/RTSPAnalysisPage.cpp`

**RTSPAnalysisPage.h**：
- `private slots:` 新增：`void onTsharkPacketsBatchReceived(const QVector<TSharkPacket>& packets);`

**RTSPAnalysisPage.cpp 构造函数**，在现有 `packetReceived` connect 旁新增：
```cpp
connect(m_tshark, &TSharkProcess::packetsReceivedBatch,
        this, &RTSPAnalysisPage::onTsharkPacketsBatchReceived,
        Qt::QueuedConnection);
```

**onTsharkPacketsBatchReceived 实现**：
```cpp
void RTSPAnalysisPage::onTsharkPacketsBatchReceived(const QVector<TSharkPacket>& packets) {
    if (!qApp->property("expert.batch.enabled").toBool()) return;
    QElapsedTimer timer;
    timer.start();
    for (const auto& pkt : packets) {
        addExpertPacketToTable(pkt);  // 阶段 1 暂用旧函数；阶段 2 改为 Model::appendBatch
    }
    qDebug() << "[PERF][UI] consume batchSize=" << packets.size()
             << "costMs=" << timer.elapsed();
}
```

保留 `onTsharkPacketReceived` 不删除（兼容）。

### 1.2 后台静默模式（新增功能）

**目标**：窗口最小化/被遮挡时，自动降低 UI 刷新频率与计算开销；回到前台自动恢复。

#### 1.2.1 行为定义

| 状态 | 触发条件 | 行为变化 |
| :--- | :--- | :--- |
| **前台** | 窗口可见（`QEvent::WindowActivate` / 非 `Qt::WindowMinimized`） | 正常 flush 间隔（默认 80ms）；UI 正常刷新 |
| **静默** | 窗口最小化或被完全遮挡（`QEvent::WindowDeactivate` / `Qt::WindowMinimized`） | flush 间隔拉长到 `expert.silent.flush_interval_ms`（默认 1000ms）；UI 槽内跳过表格行插入与图表刷新，仅保留数据采集与内存中的 Model 更新 |

#### 1.2.2 改动文件
- `src/ui/qt/RTSPAnalysisPage.h`
- `src/ui/qt/RTSPAnalysisPage.cpp`

#### 1.2.3 RTSPAnalysisPage.h 改动清单

1. 新增成员：`bool m_silentMode = false;`
2. 重写 `void changeEvent(QEvent* event) override;`
3. 重写 `void hideEvent(QHideEvent* event) override;`

#### 1.2.4 RTSPAnalysisPage.cpp 改动清单

```cpp
void RTSPAnalysisPage::changeEvent(QEvent* event) {
    if (event->type() == QEvent::WindowStateChange) {
        bool minimized = windowState() & Qt::WindowMinimized;
        if (minimized && !m_silentMode) {
            enterSilentMode();
        } else if (!minimized && m_silentMode) {
            exitSilentMode();
        }
    }
    QWidget::changeEvent(event);
}

void RTSPAnalysisPage::hideEvent(QHideEvent* event) {
    if (!m_silentMode && qApp->property("expert.silent.enabled").toBool()) {
        enterSilentMode();
    }
    QWidget::hideEvent(event);
}

void RTSPAnalysisPage::showEvent(QShowEvent* event) {
    if (m_silentMode) {
        exitSilentMode();
    }
    QWidget::showEvent(event);
}
```

**enterSilentMode() / exitSilentMode()**（private 函数）：

```cpp
void RTSPAnalysisPage::enterSilentMode() {
    m_silentMode = true;
    int silentInterval = qApp->property("expert.silent.flush_interval_ms").toInt();
    if (silentInterval <= 0) silentInterval = 1000;
    if (m_tshark) {
        m_tshark->setBatchInterval(silentInterval);
    }
    qDebug() << "[PERF][SILENT] enter interval=" << silentInterval;
}

void RTSPAnalysisPage::exitSilentMode() {
    m_silentMode = false;
    int normalInterval = qApp->property("expert.batch.interval_ms").toInt();
    if (normalInterval <= 0) normalInterval = 80;
    if (m_tshark) {
        m_tshark->setBatchInterval(normalInterval);
    }
    qDebug() << "[PERF][SILENT] exit interval=" << normalInterval;
}
```

**onTsharkPacketsBatchReceived 内静默判断**：

在现有实现开头加：
```cpp
if (m_silentMode) {
    // 静默模式：数据仍写入内存（Model/缓冲），但跳过 UI 控件操作
    // 阶段 1：暂不插入 QTableWidget 行
    // 阶段 2：只调 Model::appendBatch，不触发布局
    return;
}
```

#### 1.2.5 静默模式验收
- 窗口最小化后，`rtsp_analyzer.log` 出现 `[PERF][SILENT] enter`。
- 最小化期间 CPU 占用明显下降（与前台对比）。
- 恢复窗口后出现 `[PERF][SILENT] exit`，UI 恢复正常刷新。
- 切换过程中无崩溃、无数据丢失（采集线程仍在跑，只是 UI 不刷新）。

### 1.3 视图层最小优化

- 先做参数级：`setUniformRowHeights(true)`、关闭自动 resize、减少复杂 delegate。
- 禁用实时排序；只在用户显式点击排序时触发。
- 若确认 `QTableWidget` 是主要瓶颈，再替换为 `QTableView`（阶段 2 一并做）。
- `resizeColumnsToContents()` 只能手动触发，禁止每批次触发。

---

## 阶段 1 落地顺序（低阶 AI 按此执行）

1. **改 `main.cpp`**：补命令行参数 + app property + `qRegisterMetaType`。
2. **改 `TSharkProcess`**：新增 `m_batchTimer` / `m_pendingPackets` / `m_pendingMutex` / `m_dropCount` + `flushPending()` + `setBatchInterval()` + 新信号 `packetsReceivedBatch` + live 分支改写。
3. **改 `RTSPAnalysisPage`**：新增 batch 槽 + 连接 + `changeEvent` / `hideEvent` / `showEvent` + `enterSilentMode` / `exitSilentMode` + `m_silentMode`。
4. **验收**：
   - `rtsp_analyzer.log` 有 `[PERF][P1] flush`、`[PERF][UI] consume`、`[PERF][SILENT] enter/exit`。
   - 无崩溃（若崩溃，优先检查 metaType 是否注册）。
   - 最小化后 CPU 下降、恢复后 UI 正常。

---

## 阶段 2：架构"转正"（难度：★★★☆☆）

**目标**：在不引入大面积回归的前提下，逐步建立标准 Model/View。

### 2.1 引入 TSharkPacketModel（兼容迁移）

#### 2.1.1 新增文件
- `src/ui/qt/TSharkPacketModel.h`
- `src/ui/qt/TSharkPacketModel.cpp`

#### 2.1.2 最低实现清单

```cpp
class TSharkPacketModel : public QAbstractTableModel {
    Q_OBJECT
public:
    explicit TSharkPacketModel(QObject* parent = nullptr);
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    void appendBatch(const QVector<TSharkPacket>& batch);
private:
    QVector<TSharkPacket> m_rows;
    int m_maxRows = 10000;  // 可配置
};
```

**appendBatch 规则**：
- `batch.isEmpty()` → 直接返回。
- `m_rows.size() + batch.size() > m_maxRows` → 先 `beginRemoveRows/endRemoveRows` 移除最旧，再 `beginInsertRows/endInsertRows` 追加。
- **禁止**频繁 `beginResetModel`（会丢失选中/滚动/排序状态）。

**data() 约束**：
- 不做重计算与复杂字符串拼接。
- `headerData()` 返回静态文本。
- `ForegroundRole/BackgroundRole` 做轻量着色（可选）。

#### 2.1.3 兼容开关

- `expert.model.enabled`（默认 `false`）：
  - `false`：走旧 `QTableWidget* m_expertPacketTable` + `addExpertPacketToTable()`。
  - `true`：走 `QTableView + TSharkPacketModel`。
- 回滚：开关置回 `false` 即可。

#### 2.1.4 修改文件
- `src/ui/qt/RTSPAnalysisPage.h/.cpp`：新增 `QTableView* m_expertTableView` + `TSharkPacketModel* m_packetModel`，与 `m_expertPacketTable` 并存，开关切换显示。

### 2.2 基础异常检测

- **状态表**：`QHash<quint32 /*ssrc*/, SeqState>`，`SeqState` 含 `lastSeq` + `initialized`。
- **判定**：只在 `initialized=true` 时判定；`seq != lastSeq + 1` → 标记异常。
- **乱序容忍**：`expert.anomaly.reorder_window`（默认 0 或 2），允许 seq 小范围跳动。
- **展示**：只在 `data()` 返回 `BackgroundRole` 淡红色；禁止插入时触发 UI 额外刷新。
- **开关**：`expert.anomaly.enabled`（默认 `false`），可关闭。

---

## 阶段 3：智能化与联动（难度：★★★★★）

**目标**：前两阶段稳定后再推进。

### 3.1 协议剧本翻译层
- 引入 `ProtocolInterpreter` 类。
- 对 `SETUP/PLAY/PAUSE` 等指令做中文语义解析。
- 对 RTCP RR/SR 包提取丢包率和抖动数值。

### 3.2 跨看板深度联动
- 建立 `FocusManager`。
- 双向联动：专家看板 ↔ NALU 泳道图。
- 低风险顺序：先粗对齐（RTP timestamp/序号近似定位），再精对齐（RTCP SR NTP/RTP 映射）；无 SR 则降级并提示。

---

## 实施风险与规避

| 阶段 | 潜在风险 | 规避措施 |
| :--- | :--- | :--- |
| **阶段 0** | 没有基线，优化后难以证明收益或定位回归 | 固定测试场景 + 指标表 + 每阶段验收口径 |
| **阶段 1** | 批量导致延迟/丢数据/队列堆积 | 可配置频率；缓冲上限 + 丢弃策略 + 统计告警；开关可回滚 |
| **阶段 1** | 静默模式切换时状态不一致 | enter/exit 只改 timer interval + 标志位；采集线程不停；恢复后 UI 自动追上 |
| **阶段 2** | Model/View 替换引发交互回归 | 兼容迁移：开关切换；先后台对比一致性；批量 insert/remove，避免 reset |
| **阶段 3** | 联动依赖数据对齐，误差导致"跳错位置" | 先粗对齐后精对齐；无 SR 则降级并提示；所有联动可关闭 |

---

## 自动化验证与 AI 自动测试方案

### A. 为什么需要
- 专家模式性能问题常见：卡顿、内存增长、偶发崩溃、解析异常。
- 没有自动回归会陷入"修一次、换个场景又报错"的循环。

### B. 最小可行自动测试
- **数据集**：1 个稳定 RTSP + 1-2 个 pcap（覆盖高包率/乱序/丢包）。
- **脚本化运行**：启动应用 → 打开专家模式 → 运行 N 分钟 → 导出日志/指标 → 自动判定。
- **自动判定规则**：
  - 进程未崩溃、无重复致命错误日志。
  - 5 分钟内存增长 < 阈值。
  - UI 批处理频率稳定在配置范围内（无持续堆积）。
  - 静默模式切换无异常（`[PERF][SILENT] enter/exit` 成对出现）。

### C. 自动化输出要求（让 AI 能判定通过/失败）

**必须产物**（每次测试一份目录）：
- `run.log`：完整日志（包含 `[PERF]` 行）。
- `metrics.json`：关键指标 JSON。

**metrics.json 最小字段**：
- `duration_sec`
- `flush_per_sec_avg`
- `batch_size_avg`
- `drop_count_total`
- `memory_rss_mb_start` / `memory_rss_mb_end` / `memory_rss_mb_peak`
- `fatal_error_count`
- `silent_mode_transitions`（enter/exit 成对次数）

**通过/失败规则**：
- `fatal_error_count == 0`
- `memory_rss_mb_end - memory_rss_mb_start < memory_growth_limit_mb`
- `drop_count_total < drop_limit`
- `silent_mode_transitions` enter 与 exit 次数相等（无卡在静默状态）

### D. AI 在自动测试中的作用
- **失败归因**：读取日志/指标/崩溃栈，归类为"UI 队列堆积 / 内存泄漏 / 解析异常 / 线程死锁 / 静默切换异常"。
- **生成回归用例**：从报错日志提取触发条件，建议新增 pcap/场景标签。
- **参数自适应探索（可选）**：对批处理间隔、缓冲上限、静默间隔做小范围扫描，寻找安全区间。

---

## 当前建议（低风险推进顺序）

1. **先做阶段 0**：把基线、指标、自动回归跑通。
2. **再做阶段 1**：批量 flush + 后台静默 + 视图参数优化。
3. **最后做阶段 2**：引入 Model 的兼容迁移，保持开关与回滚通道。
4. **阶段 3**：等性能与稳定性指标稳定后再启动。
