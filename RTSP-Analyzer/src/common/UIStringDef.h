#ifndef UI_STRING_DEF_H
#define UI_STRING_DEF_H

#include <QString>

namespace nccs {
namespace ui {

/**
 * @brief UI Static Strings Definition
 * All Chinese strings and status messages are centralized here to prevent C2001 encoding errors 
 * and support future localization (i18n).
 */
class Strings {
public:
    // Tab Names
    static inline const QString TabOverview = QString::fromUtf8("概览仪表盘");
    static inline const QString TabSequence = QString::fromUtf8("交互信令图");
    static inline const QString TabDeepAnalysis = QString::fromUtf8("深度协议分析");
    static inline const QString TabDiagnosisLog = QString::fromUtf8("诊断日志");

    // Dashboard Titles
    static inline const QString ScoreCompliance = QString::fromUtf8("协议合规性");
    static inline const QString ScoreTransport = QString::fromUtf8("传输健康度");
    static inline const QString ScoreCodec = QString::fromUtf8("编解码性能");
    static inline const QString TotalScore = QString::fromUtf8("系统总分");

    // Status Messages
    static inline const QString StatusConnecting = QString::fromUtf8("正在连接...");
    static inline const QString StatusConnected = QString::fromUtf8("已连接");
    static inline const QString StatusDisconnected = QString::fromUtf8("连接已断开");
    static inline const QString StatusAnalyzing = QString::fromUtf8("正在分析...");
    static inline const QString StatusStopped = QString::fromUtf8("分析已停止");

    // Protocol Tree Header
    static inline const QString ProtocolAnalysisTitle = QString::fromUtf8("协议层级解析 (Frame %1)");
    static inline const QString LoadingFromBackend = QString::fromUtf8("正在从后端请求详情...");
    static inline const QString LocalCacheHit = QString::fromUtf8("来自本地实时引擎");
    static inline const QString ProbeTimeout = QString::fromUtf8("⚠️ 后端响应超时");

    // Log View Titles
    static inline const QString LogFrontend = QString::fromUtf8("前端交互日志");
    static inline const QString LogBackend = QString::fromUtf8("后端引擎日志");

    // Dialogs
    static inline const QString DialogWarning = QString::fromUtf8("警告");
    static inline const QString DialogError = QString::fromUtf8("错误");
    static inline const QString DialogInfo = QString::fromUtf8("提示");
};

} // namespace ui
} // namespace nccs

#endif // UI_STRING_DEF_H
