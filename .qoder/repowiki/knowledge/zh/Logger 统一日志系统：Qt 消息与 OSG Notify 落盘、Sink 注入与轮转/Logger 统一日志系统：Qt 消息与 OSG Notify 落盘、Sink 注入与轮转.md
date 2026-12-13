---
kind: logging_system
name: Logger 统一日志系统：Qt 消息与 OSG Notify 落盘、Sink 注入与轮转
category: logging_system
scope:
    - '**'
source_files:
    - src/core/Logger.h
    - src/core/Logger.cpp
    - tests/tst_logger.cpp
    - src/converter/ConvertWorker.cpp
    - src/loader/AsyncGdalLoader.cpp
---

## 1. 使用的系统与框架

项目没有引入第三方日志库，而是自实现了一个轻量级 Logger 单例（位于 src/core/Logger.h / Logger.cpp），其职责是把三类来源统一写入文件：

- Qt 消息通道：通过 qInstallMessageHandler(qtMessageHandler) 安装自定义处理器，把 QtDebugMsg/InfoMsg/WarningMsg/CriticalMsg/FatalMsg 映射为 DEBUG/INFO/WARN/ERROR/FATAL。
- OSG notify：通过继承 osg::NotifyHandler 的 OsgLogHandler 替换默认 handler，把 osg::NotifySeverity 映射为 OSG-ALWAYS/FATAL/WARN/NOTICE/INFO/DEBUG/TRACE 前缀。
- 业务代码直接调用 Logger::info/warn/error。

所有输出最终由 writeLine() 以固定格式追加到 PicModelViewer.log。

## 2. 关键文件

- src/core/Logger.h：Logger 类声明，包含 init/shutdown/logFilePath/setSink/info/warn/error/fatalOsgIssueDetected/clearFatalOsgIssue/osgNotify。
- src/core/Logger.cpp：全部实现：线程安全写文件、日志轮转、Qt/OSG 桥接、致命问题标记。
- tests/tst_logger.cpp：验证 Sink 注入、恢复默认文件日志、行格式与追加行为。
- src/converter/ConvertWorker.cpp：批量转换流程中 Logger::info/warn 的典型用法。
- src/loader/AsyncGdalLoader.cpp：GDAL 异步加载超时与丢弃结果时记录 warn/info。

## 3. 架构与设计约定

### 3.1 初始化与生命周期

- Logger::init(logDir) 是幂等的（内部用 s_installed 守卫），重复调用无副作用。
- 未指定 logDir 时回退顺序：QStandardPaths::writableLocation(AppDataLocation)/logs -> QDir::tempPath()/PicModelViewer/logs；两者都不可写则禁用文件日志并打印一行 stderr 提示，不会崩溃。
- 启动时自动附加 ---- application started ---- 与 log file: ... 两行；shutdown() 附加 ---- application stopped ----。
- shutdown() 显式恢复之前的 Qt 与 OSG handler，并在 osg.dll 仍存活时释放 OsgLogHandler，避免静态析构阶段卸载 dll 导致的崩溃。

### 3.2 输出格式与级别

writeLine() 输出的每一行形如：yyyy-MM-dd HH:mm:ss.zzz [LEVEL] [tid 0xHEX] message。级别字符串：INFO / WARN / ERROR（业务 API）以及 OSG-* 系列（来自 OSG）。Qt 的 Warning 及以上还会同时 std::fputs 到 stderr。

### 3.3 Sink 注入机制

Logger::Sink = std::function<void(const QString& level, const QString& message)>。setSink() 在锁内拷贝出函数对象后在锁外调用，避免回调内部再写日志导致死锁。测试通过 setSink(...) 收集日志，setSink(nullptr) 恢复默认文件写入。

### 3.4 线程安全

全局 QMutex s_mutex 保护 s_file、s_writtenBytes、s_sink 等状态；fatalOsgIssue 使用 std::atomic<bool>。writeLine() 对每个调用加锁，保证并发写入不交错。

### 3.5 日志轮转

常量 kMaxLogBytes = 8 * 1024 * 1024（8MB）。启动时若已有同名 .1 文件先删除再重命名当前文件。运行期累计字节数达到阈值时关闭句柄 -> 轮转 -> 重新打开，因为无法对已打开的文件描述符做 rename。

### 3.6 OSG 致命问题检测

isFatalOsgMessage() 匹配包含 osgAnimation 或 Old osgAnimation file format 的消息；命中且 severity <= WARN 时置位 s_fatalOsgIssue。Logger::fatalOsgIssueDetected() 暴露给 ModelLoader，用于在加载结束后阻止残缺场景进入渲染管线。

### 3.7 编码处理

decodeOsgText() 先用 UTF-8 解析 OSG 消息，出现 0xFFFD 替换字符时退回 fromLocal8Bit()，解决中文路径乱码问题。

## 4. 观察到的约定与约束

- 应用内日志应通过 Logger::info/warn/error，而非直接 qDebug 或 printf；Qt 与 OSG 的输出已由 init() 接管。
- info 用于正常流程节点（如 batch convert started、application started），warn 用于可恢复异常（如 convert failed、GDAL loader thread did not finish in time），error 用于严重错误。
- setSink 的设计意图是测试与嵌入场景收集日志，生产环境保持 nullptr 走文件。
- init() 在目录创建失败时静默降级到临时目录，两者都失败则禁用文件日志，这是被注释明确说明的行为。
- 日志文件名固定为 PicModelViewer.log，位于 logs/ 子目录。
- 行格式固定：时间戳 + [LEVEL] + [tid 0x...] + 正文，由 tests/tst_logger.cpp 中的断言固化（第 80-82 行检查 [INFO] 与 [tid 0x）。
- 日志大小上限：单文件 8MB，超出即轮转为 .1。
- qtMessageHandler 中 type >= QtWarningMsg 分支无条件写入 stderr。
- OsgLogHandler::notify 只转发到 Logger::osgNotify，不做额外过滤。

## 5. 适用性判断

该仓库存在完整的、跨模块复用的日志子系统（Logger 类 + Qt/OSG 双桥接 + Sink 注入 + 单元测试），因此本类别适用。