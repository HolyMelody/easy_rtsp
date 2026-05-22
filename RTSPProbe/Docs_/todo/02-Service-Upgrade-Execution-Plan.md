# RTSP-Analyzer 后端 Probe 引擎服务化升级：执行方案 (Execution Plan)

**执行背景**：根据 `Docs_/architect/Back-End-Service-Upgrade.md` 的紧急指令，Probe 引擎需从“离线报告器”转型为“实时服务中心”。
**执行目标**：实现 TCP 二进制协议实时推送、报文详情毫秒级检索、高码率背压控制。

---

## 阶段一：高性能磁盘存储系统 (P0 - 详情溯源)
**目标**：实现 O(1) 随机访问，响应时间 < 50ms。

1.  **实现轻量级索引器 (`PacketIndexer`)**：
    *   **统一索引字段**：所有存储逻辑严禁使用 `frame_number`，统一使用 `frame_id (uint64)`。
    *   **存储选择**：采用二进制索引文件（`.idx`）。
    *   **数据结构**：`frame_id (uint64) | offset (uint64) | length (uint32)`。
    *   **明细存储**：TShark 输出的原始 JSON 详情直接追加写入二进制文件 (`.pdata`)。
2.  **顺序写入与内存映射**：
    *   捕获到报文后，解析 JSON 直接追加至 `.pdata` 尾部。
    *   通过 `_fseeki64` 获取当前文件指针，作为索引项的 `offset`。
    *   后端启动时，将 `.idx` 内容加载进 `QHash<quint64, PacketIndexItem>`，确保查询不触发磁盘 IO。
3.  **详情查询接口**：
    *   在 `ProbeTcpServer` 中拦截 `Type 3` 请求。
    *   基于 `frame_id(uint64)` 在索引中进行 O(1) 或 O(logN) 检索，利用文件 `seek` 快速读取 JSON。
    *   并发请求必须依赖帧头的 `request_id` 做请求-响应匹配（避免快速点击导致详情串包）。

---

## 阶段二：实时报文推送管线 (P0 - 二进制对接)
**目标**：打通 Type 101 (Index) 和 Type 100 (Summary) 的推送。

1.  **推送队列设计**：
    *   为每个 `CaptureContext` 建立独立的推送环形缓冲区。
    *   **Type 100 (Summary)**：固定 1s 频率推送，聚合 Jitter、Loss、PPS、BPS。
    *   **Type 101 (Packet Index)**：报文到达即推送（摘要模式），包含 `frame_no | proto | time | ssrc | seq | info`。
2.  **二进制序列化**：
    *   使用 `common/Protocol.h` 中定义的结构体，确保端对端对齐（大端序/字节对齐）。
    *   对大包详情 `Type 102 (PACKET_DETAIL)` 必须支持分片（Chunk），通过帧头 Flags 标识分片，避免单条详情阻塞推送管线。

---

## 阶段三：并发流控与背压系统 (P1 - 稳定性保证)
**目标**：在 100Mbps/20万PPS 极端压力下保证 Hub UI 不挂。

1.  **动态采样策略**：
    *   监控推送缓冲区负载。
    *   **正常负载**：100% 报文摘要推送。
    *   **高负载 (阈值 70%)**：降采样推送（每 10 个包推送 1 个，或仅推送 I 帧/控制包）。
    *   **超载 (阈值 90%)**：停止 Type 101 推送，仅保留 Type 100 Summary，确保“活体心跳”。
2.  **资源回收机制**：
    *   检测到 Hub TCP 断开后，立即执行 `stopCapture()`，释放 TShark 进程与磁盘缓冲区。

---

## 阶段四：FFmpeg 画像集成 (P2 - 深度解析)
**目标**：解析 SPS/PPS 提取编码特征。

1.  **NALU 画像器**：
    *   集成 `libavcodec`。
    *   捕获到 RTP 中的 SPS/PPS 后，解析出 `width | height | profile | level | reference_frames`。
    *   将画像结果作为 `Type 110 (MEDIA_INFO)` 推送，并在 HTML 报告中展示。

---
**执行负责人：Cascade (AI Assistant)**
**状态：方案待批复，批复后立即进入 Phase 1 开发。**
