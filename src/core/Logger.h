#pragma once

#include <QString>

#include <functional>

// 应用日志：把 Qt 日志、OSG notify 输出统一落盘，便于事后诊断
// “加载某模型后崩溃 / 转换失败”这类无界面报错的问题。
class Logger
{
public:
    // 日志落盘器：参数是级别（INFO/WARN/ERROR/OSG-*）与正文。
    // 默认写文件；测试或嵌入场景可注入自己的实现（如收集到内存），
    // 传空函数则恢复默认文件写入。
    using Sink = std::function<void(const QString& level, const QString& message)>;

    // 安装 Qt 消息处理器与 OSG NotifyHandler。logDir 为空时写入
    // <AppDataLocation>/logs/。重复调用无副作用。
    static void init(const QString& logDir = QString());
    static void shutdown();

    static QString logFilePath();

    // 注入/清除日志落盘器（线程安全，不影响已写入的内容）
    static void setSink(Sink sink);

    // 线程安全的追加写日志（自动附加时间戳与线程 id）
    static void info(const QString& message);
    static void warn(const QString& message);
    static void error(const QString& message);

    // OSG 是否报告过致命级问题（如旧版 osgAnimation 文件格式）。
    // ModelLoader 在加载结束后检查该标记，阻止残缺场景进入渲染管线。
    static bool fatalOsgIssueDetected();
    static void clearFatalOsgIssue();

    // 供 OSG NotifyHandler 转发
    static void osgNotify(int severity, const char* message);

private:
    static void writeLine(const char* level, const QString& message);
};
