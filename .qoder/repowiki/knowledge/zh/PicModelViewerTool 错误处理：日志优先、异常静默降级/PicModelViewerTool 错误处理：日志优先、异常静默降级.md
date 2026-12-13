---
kind: error_handling
name: PicModelViewerTool 错误处理：日志优先、异常静默降级
category: error_handling
scope:
    - '**'
source_files:
    - src/core/Logger.h
    - src/core/Logger.cpp
    - src/render/OSGWidget.cpp
    - src/core/FormatRegistry.h
---

## 1. 采用的系统/方法

仓库没有定义统一的错误类型体系（无 `class *Error`、无 sentinel error code、无自定义 `QException`），也没有使用 `throw/catch` 在业务层传播错误。错误处理以 **日志 + 静默降级** 为主，辅以 OSG 致命问题标记。

- 统一日志子系统：`src/core/Logger.h/.cpp` 提供 `Logger::info/warn/error` 静态接口，把 Qt 消息处理器与 OSG NotifyHandler 桥接到文件落盘（默认 `<AppDataLocation>/logs/PicModelViewer.log`），并支持通过 `Logger::setSink` 注入测试用 Sink。
- 运行时容错：仅在渲染优化路径中捕获异常（`OSGWidget::optimizeSceneGraph` 中的 `catch (...)`），注释明确“Optimizer 绝不能把应用带崩；退回到未优化的节点”。
- 无 `throw` / `catch` / `qCritical` / `qWarning` / `qDebug` / `qFatal` / `Q_ASSERT` / `assert` 出现在业务代码中（全仓 grep 仅命中上述一处 `catch (...)`）。

## 2. 关键文件

- `src/core/Logger.h` — 日志 API 声明（`init/shutdown/logFilePath/setSink/info/warn/error/fatalOsgIssueDetected/clearFatalOsgIssue/osgNotify`）。
- `src/core/Logger.cpp` — 日志实现：Qt 消息处理器 `qtMessageHandler`、OSG NotifyHandler `OsgLogHandler`、日志轮转（`kMaxLogBytes = 8MB`）、线程安全写入、致命 OSG 问题标记。
- `src/render/OSGWidget.cpp` — 唯一使用 `try/catch` 的位置（第 66 行），用于 `osgUtil::Optimizer` 调用失败时回退到未优化场景图。
- `src/core/FormatRegistry.h` — 格式注册表，返回 `bool isSupported(...)` 等判定而非抛错，由调用方决定 UI 行为。

## 3. 架构与约定

### 3.1 日志即主要错误通道

`Logger::init` 安装 Qt 消息处理器与 OSG NotifyHandler，将 `QtWarningMsg` 及以上映射为 `WARN`/`ERROR`/`FATAL` 级别写入文件，同时 Warning 及以上输出到 `stderr`。`Logger::warn` / `Logger::error` 是业务侧记录问题的入口。

### 3.2 致命 OSG 问题标记

`Logger::isFatalOsgMessage` 匹配包含 `"osgAnimation"` 或 `"Old osgAnimation file format"` 的消息，置位原子标志 `s_fatalOsgIssue`；`Logger::fatalOsgIssueDetected()` / `clearFatalOsgIssue()` 供上层（如 `ModelLoader`）在加载结束后检查，阻止残缺场景进入渲染管线。这是“错误状态”跨模块传播的唯一显式机制。

### 3.3 日志不可用不阻断主流程

`Logger::init` 在目录不可写时退回临时目录，两者都不可用时打印一行 stderr 提示并禁用文件日志；`openLogFile` 失败则保持 `s_file == nullptr`，后续写入直接丢弃。设计意图是“日志不可用不能影响主流程”。

### 3.4 异常仅用于防御性兜底

全仓唯一的 `try/catch (...)` 位于 `OSGWidget::optimizeSceneGraph`，捕获所有异常后静默忽略，保证渲染始终可用。未见任何业务函数抛出异常或被捕获。

## 4. 约定与约束

- **不使用异常进行控制流**：仓库中不存在 `throw`、`catch`（除上述防御性兜底）、`QException`、`std::exception` 派生类、`Q_ASSERT` / `assert`。错误信息通过 `Logger::warn` / `Logger::error` 记录。
- **API 以布尔返回值表达失败**：例如 `FormatRegistry::isSupported`、`FormatRegistry::categoryOf` 返回 `bool` / `FileCategory`，由调用方决定是否显示错误提示。
- **日志级别映射固定**：`QtDebugMsg→DEBUG`、`QtInfoMsg→INFO`、`QtWarningMsg→WARN`、`QtCriticalMsg→ERROR`、`QtFatalMsg→FATAL`（见 `Logger.cpp` 的 `qtMessageHandler`）。
- **日志文件轮转阈值**：`kMaxLogBytes = 8 * 1024 * 1024`，超过后关闭句柄 → 重命名为 `.1` → 重新打开（见 `rotateIfNeeded` / `writeLine`）。
- **致命 OSG 问题检测规则**：只要 OSG 通知中包含 `"osgAnimation"` 或 `"Old osgAnimation file format"`，即视为致命（见 `isFatalOsgMessage`）。
- **日志线程安全**：`writeLine` 内部持 `QMutex`，但回调 `Sink` 在锁外调用以避免死锁（见 `writeLine` 注释）。
- **日志落盘器可替换**：`Logger::setSink` 允许注入自定义 `Sink`（`std::function<void(const QString& level, const QString& message)>`），传空函数恢复默认文件写入，便于测试收集日志。
- **日志初始化幂等**：`Logger::init` 通过 `s_installed` 守卫，重复调用无副作用；`shutdown` 负责还原 Qt 消息处理器与 OSG NotifyHandler。

综上，该仓库的错误处理策略是：**以结构化日志作为主要诊断手段，以布尔返回值和全局致命标记作为错误传播方式，对第三方库（OSG）异常做静默降级兜底，不依赖异常机制**。