# RTSP Analyzer 详尽术语与技术手册 (Comprehensive Glossary)

本手册是 RTSP Analyzer 项目的权威术语字典，涵盖了从网络底层抓包到应用层 UI 组件的所有技术定义。

---

## 1. 基础网络与传输协议 (Foundational Networking)

| 术语/缩写 | 全称 | 标记 | 作用/定义 |
| :--- | :--- | :--- | :--- |
| **TCP** | Transmission Control Protocol | **[Code]** | 面向连接的可靠传输。在 RTSP 中有两种用法：1. 传输 RTSP 控制信令；2. 交织模式（Interleaved Mode）下传输 RTP/RTCP。 |
| **UDP** | User Datagram Protocol | **[Code]** | 无连接不可靠传输。流媒体默认选择，因其无重传机制，延迟最低。项目通过 `RTPParser` 处理 UDP 丢包。 |
| **HTTP** | HyperText Transfer Protocol | **[Code]** | 用于项目与后端 RESTful API 的交互，或在某些混合流环境下获取媒体元数据。 |
| **IPv4/IPv6** | Internet Protocol | - | 网络层寻址。项目支持 IPv6 环境下的 TShark 流量过滤（ICMPV6）。 |
| **MTU** | Maximum Transmission Unit | - | 最大传输单元（通常为 1500 字节）。超过此值的视频帧会被切割为多个 RTP 分片（如 FU-A）。 |
| **TLS/SSL** | Transport Layer Security | - | 安全传输层，用于 HTTPS 或加密的 RTSPS 链接。 |

---

## 2. 运行时网络环境协议 (Discovery & Environmental)

这些协议通常由 TShark 捕获，反映了监控设备所在的局域网环境特征。

| 协议 | 全称 | 中文名 | 技术背景 |
| :--- | :--- | :--- | :--- |
| **ARP** | Address Resolution Protocol | 地址解析协议 | 根据 IP 地址获取物理 MAC 地址，是局域网通信的基础。 |
| **ICMP/V6** | Internet Control Message Protocol | 网络控制消息协议 | 常见的 `ping` 命令即基于此。在 IPv6 中负责邻居发现。 |
| **IGMP** | Internet Group Management Protocol | 网际组管理协议 | 管理多播组成员。如果 RTSP 使用多播（Multicast）模式，则必有此协议。 |
| **SSDP** | Simple Service Discovery Protocol | 简单服务发现协议 | **UPnP** 的基础，IPC 摄像头通过它向局域网广播自己的存在。 |
| **MDNS** | Multicast DNS | 组播 DNS | 允许在没有 DNS 服务器的局域网内通过 `.local` 域名发现设备。 |
| **LLMNR** | Link-Local Multicast Name Resolution | 链路本地组播名称解析 | Windows 特有的局域网名称解析协议，作用类似 MDNS。 |
| **NBNS** | NetBIOS Name Service | NetBIOS 名称服务 | 较老旧的局域网名称解析，常见于老款网络摄像机。 |
| **DNS** | Domain Name System | 域名系统 | 将海康/大华等设备的域名地址转换为 IP 地址。 |
| **DHCP/V6** | Dynamic Host Configuration Protocol | 动态主机配置协议 | 负责为局域网内的摄像头自动分配 IP 地址。 |
| **XML** | eXtensible Markup Language | 可扩展标记语言 | **ONVIF** 协议的核心载体，用于描述设备能力和控制命令。 |

---

## 3. RTSP 核心控制信令 (RTSP Signaling Methods)

项目在 `RTSPHeaderParser` 和 `ComplianceScorer` 中对这些方法进行了深度解析。

| 方法 | 全称 | 代码支持 | 详尽释义 |
| :--- | :--- | :--- | :--- |
| **OPTIONS** | Options | **[Code]** | 握手第一步。查询服务器能力，确定是否支持 `PLAY`, `SETUP` 等。 |
| **DESCRIBE** | Describe | **[Code]** | 关键步骤。获取 **SDP**（会话描述），确定音视频编码、时钟频率等。 |
| **SETUP** | Setup | **[Code]** | 建立媒体传输通道。确定是 TCP 还是 UDP 传输，分配端口号。 |
| **PLAY** | Play | **[Code]** | 正式开始推流。服务器开始发送 RTP 包。 |
| **PAUSE** | Pause | **[Code]** | 暂停推流。服务器保留会话，客户端可稍后继续 PLAY。 |
| **TEARDOWN** | Teardown | **[Code]** | 结束会话。释放所有服务器资源和端口。 |
| **GET_PARAMETER** | Get Parameter | **[Code]** | 1. 获取设备信息；2. 作为**保活（Keep-alive）**包，防止防火墙断开连接。 |
| **SET_PARAMETER** | Set Parameter | **[Code]** | 动态修改流参数，或用于特定设备的私有控制逻辑。 |
| **ANNOUNCE** | Announce | **[Code]** | 实时更新媒体描述信息，或用于客户端向服务器推送流（录制模式）。 |

---

## 4. 媒体载荷与编码细节 (Codec & Payload)

这些术语在 `NALUParser` 和 `GOPMetrics` 中被量化。

| 缩写 | 全称 | 作用/定义 |
| :--- | :--- | :--- |
| **NALU** | Network Abstraction Layer Unit | H.264/H.265 的最小传输单元。项目支持解析 30+ 种 NALU 类型。 |
| **GOP** | Group of Pictures | **画面组**。指两个 I 帧（关键帧）之间的连续帧序列。项目通过 `GOPMetrics` 实时监控其帧数长度和时间跨度，是评估视频流稳定性的核心指标。 |
| **FU-A / FU** | Fragmentation Unit | 分片单元。当一帧（如 I 帧）太大超过 MTU 时，会被拆分为多个 FU 包发送。 |
| **STAP-A** | Single-Time Aggregation Packet | 聚合包。将多个小的 NALU（如 SPS, PPS）封装在一个 RTP 包中以节省开销。 |
| **IDR** | Instantaneous Decoding Refresh | 即时解码刷新。一种特殊的 I 帧，解码器收到它后必须立即清空缓存重新开始。 |
| **SPS** | Sequence Parameter Set | 包含视频分辨率、Profile、Level 等解码最核心参数。 |
| **PPS** | Picture Parameter Set | 包含熵编码、切片组等图像级配置。 |
| **VPS** | Video Parameter Set | **H.265 特有**。描述多层流的全局特征。 |
| **SEI** | Supplemental Enhancement Information | 补充增强信息。通常携带厂商私有数据（如智能分析结果、时间戳文字）。 |

---

## 5. 项目特有组件与逻辑 (System Components)

| 组件类名 | 作用/定义 | 技术亮点 |
| :--- | :--- | :--- |
| **RTSPAnalyzerThread** | 核心分析引擎 | 采用多线程隔离，利用 FFmpeg 拦截信令并进行异步分析。 |
| **TSharkParserWorker** | 流量解析器 | 实时解析 TShark 输出的 JSON 格式数据流。 |
| **ProtocolPieWidget** | 协议分布图表 | 响应式 UI 组件，支持 40+ 种协议颜色的动态映射。 |
| **ComplianceScorer** | 合规性评分器 | 基于 RFC 2326 标准，对 RTSP 交互流程进行量化打分。 |
| **GOPMetrics** | 画面组指标 | 实时计算 GOP 长度、稳定性及 PTS 抖动。 |
| **SDPTranslator** | SDP 翻译引擎 | 将晦涩的 `a=fmtp:96 profile-level-id=640029` 翻译为“H.264 高级配置 4.1”。 |
