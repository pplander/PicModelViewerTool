# 日志系统 (Logger)

<cite>
**本文引用的文件**
- [src/core/Logger.h](file://src/core/Logger.h)
- [src/core/Logger.cpp](file://src/core/Logger.cpp)
- [tests/tst_logger.cpp](file://tests/tst_logger.cpp)
- [src/main.cpp](file://src/main.cpp)
</cite>

## 目录

1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能考量](#性能考量)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：常用操作与示例路径](#附录常用操作与示例路径)

## 简介

Logger 是本项目统一日志子系统，负责把 Qt 消息、OSG Notify 输出以及业务代码中的日志统一落盘。它提供线程安全的写入接口、可插拔的日志落盘器、自动的文件轮转机制，以及与 OSG 致命问题检测的联动。日志默认输出到应用数据目录下的 `logs` 子目录，文件名固定为 `PicModelViewer.log`；当达到大小阈值时，旧日志会被重命名为 `.1` 后缀，形成简单的单文件轮转策略。

该设计的目标是让“加载模型后崩溃”“转换失败”等无界面报错场景具备可追溯的诊断依据，同时避免日志写入影响主流程稳定性。

## 项目结构

Logger 相关代码集中在 `src/core` 目录，测试用例位于 `tests` 目录，应用启动入口在 `src/main.cpp` 中调用初始化逻辑。

```mermaid
graph TB
A["src/main.cpp<br/>应用启动"] --> B["src/core/Logger.h<br/>Logger 声明"]
A --> C["src/core/Logger.cpp<br/>Logger 实现"]
D["tests/tst_logger.cpp<br/>单元测试"] --> C
E["Qt 消息系统"] --> C
F["OSG Notify 系统"] --> C
G["文件系统<br/>PicModelViewer.log"] --> C
```

**图表来源**
- [src/main.cpp:42-65](file://src/main.cpp#L42-L65)
- [src/core/Logger.h:1-43](file://src/core/Logger.h#L1-L43)
- [src/core/Logger.cpp:1-343](file://src/core/Logger.cpp#L1-L343)
- [tests/tst_logger.cpp:1-87](file://tests/tst_logger.cpp#L1-L87)

**章节来源**
- [src/main.cpp:42-65](file://src/main.cpp#L42-L65)
- [src/core/Logger.h:1-43](file://src/core/Logger.h#L1-L43)
- [src/core/Logger.cpp:1-343](file://src/core/Logger.cpp#L1-L343)
- [tests/tst_logger.cpp:1-87](file://tests/tst_logger.cpp#L1-L87)

## 核心组件

Logger 以静态类形式暴露 API，核心职责包括：

- 生命周期管理：`init()` 安装 Qt 消息处理器与 OSG NotifyHandler，`shutdown()` 恢复并释放资源。
- 日志级别写入：`info()`、`warn()`、`error()` 线程安全追加写。
- 目标位置控制：通过 `setSink()` 注入自定义落盘器，清空则恢复默认文件写入。
- 文件管理：自动创建目录、打开文件、运行期轮转、失败恢复。
- OSG 集成：将 OSG 通知映射为日志级别，检测致命问题并设置标记。

关键类型与成员：

| 名称 | 类型 | 说明 |
|---|---|---|
| `Sink` | `std::function<void(const QString&, const QString&)>` | 日志落盘回调，参数为级别与正文 |
| `init(logDir)` | 静态方法 | 安装处理器、准备日志目录与文件 |
| `shutdown()` | 静态方法 | 恢复 Qt/OSG 处理器、关闭文件句柄 |
| `logFilePath()` | 静态方法 | 返回当前日志文件路径 |
| `setSink(sink)` | 静态方法 | 注入或清除落盘器 |
| `info/warn/error` | 静态方法 | 线程安全写入对应级别日志 |
| `fatalOsgIssueDetected/clearFatalOsgIssue` | 静态方法 | 查询/清除 OSG 致命问题标记 |
| `osgNotify(severity, message)` | 静态方法 | OSG 通知桥接入口 |
| `writeLine(level, message)` | 私有方法 | 实际落盘逻辑（含时间戳、线程 id、轮转） |

**章节来源**
- [src/core/Logger.h:1-43](file://src/core/Logger.h#L1-L43)
- [src/core/Logger.cpp:155-343](file://src/core/Logger.cpp#L155-L343)

## 架构总览

Logger 处于 Qt 消息层与 OSG 通知层之上，向下对接文件系统，向上为业务模块提供统一日志 API。

```mermaid
graph TB
subgraph "上层"
App["业务模块<br/>调用 info/warn/error"]
QtMsg["Qt 消息系统"]
OSG["OSG Notify 系统"]
end
subgraph "Logger"
Handler["qtMessageHandler / OsgLogHandler"]
Bridge["Logger::osgNotify"]
Writer["Logger::writeLine"]
Sink["Sink 回调"]
File["QFile 常驻句柄"]
end
subgraph "外部"
Stderr["stderr"]
Disk["磁盘文件<br/>PicModelViewer.log"]
end
App --> Writer
QtMsg --> Handler
OSG --> Handler
Handler --> Writer
Bridge --> Writer
Writer --> Sink
Writer --> File
Sink --> Stderr
File --> Disk
```

**图表来源**
- [src/core/Logger.cpp:74-113](file://src/core/Logger.cpp#L74-L113)
- [src/core/Logger.cpp:248-301](file://src/core/Logger.cpp#L248-L301)
- [src/core/Logger.cpp:328-342](file://src/core/Logger.cpp#L328-L342)

## 详细组件分析

### Logger 类与内部状态

Logger 使用命名空间内静态变量维护全局状态，包括互斥锁、日志文件路径、常驻文件句柄、已写字节数、Qt 与 OSG 的原处理器指针、安装标志、致命问题原子标记以及 Sink 回调。

```mermaid
classDiagram
class Logger {
+init(logDir) void
+shutdown() void
+logFilePath() QString
+setSink(sink) void
+info(message) void
+warn(message) void
+error(message) void
+fatalOsgIssueDetected() bool
+clearFatalOsgIssue() void
+osgNotify(severity, message) void
-writeLine(level, message) void
}
class OsgLogHandler {
+notify(severity, message) void
}
class State {
+s_mutex QMutex
+s_filePath QString
+s_file QFile*
+s_writtenBytes qint64
+s_prevQtHandler QtMessageHandler
+s_installed bool
+s_fatalOsgIssue atomic<bool>
+s_sink Sink
}
Logger --> State : "使用"
OsgLogHandler --> Logger : "转发到 osgNotify"
```

**图表来源**
- [src/core/Logger.h:9-42](file://src/core/Logger.h#L9-L42)
- [src/core/Logger.cpp:18-27](file://src/core/Logger.cpp#L18-L27)
- [src/core/Logger.cpp:74-84](file://src/core/Logger.cpp#L74-L84)

**章节来源**
- [src/core/Logger.h:9-42](file://src/core/Logger.h#L9-L42)
- [src/core/Logger.cpp:18-27](file://src/core/Logger.cpp#L18-L27)

### 日志级别处理与输出格式

Qt 消息类型被映射为内部级别字符串：

| Qt 消息类型 | 内部级别 | 是否输出到 stderr |
|---|---|---|
| `QtDebugMsg` | DEBUG | 否 |
| `QtInfoMsg` | INFO | 否 |
| `QtWarningMsg` | WARN | 是 |
| `QtCriticalMsg` | ERROR | 是 |
| `QtFatalMsg` | FATAL | 是 |

日志行格式包含时间戳、级别和线程 id，便于多进程/多线程诊断。若 Qt 消息上下文包含源文件与行号，会附加到正文前。

```mermaid
flowchart TD
Start(["收到 Qt 消息"]) --> MapLevel["映射级别字符串"]
MapLevel --> BuildLine["拼接正文与上下文"]
BuildLine --> CheckStderr{"级别 >= Warning?"}
CheckStderr --> |是| PrintStderr["输出到 stderr"]
CheckStderr --> |否| SkipStderr["跳过 stderr"]
PrintStderr --> Dispatch["按级别分发到 warn/error/info"]
SkipStderr --> Dispatch
Dispatch --> Write["Logger::writeLine"]
Write --> End(["完成"])
```

**图表来源**
- [src/core/Logger.cpp:87-113](file://src/core/Logger.cpp#L87-L113)
- [src/core/Logger.cpp:271-277](file://src/core/Logger.cpp#L271-L277)

**章节来源**
- [src/core/Logger.cpp:87-113](file://src/core/Logger.cpp#L87-L113)
- [src/core/Logger.cpp:271-277](file://src/core/Logger.cpp#L271-L277)

### OSG 通知桥接与致命问题检测

OSG 通知通过 `OsgLogHandler` 转发到 `Logger::osgNotify`。内部函数将 OSG 严重级别映射为字符串标签，并对文本进行 UTF-8 解码，遇到替换字符时回退到本地编码，以避免中文路径乱码。

当 OSG 报告警告及以上且消息包含特定关键字（如 `osgAnimation` 或旧版文件格式提示）时，设置致命问题标记。上层加载逻辑可在加载结束后检查该标记，阻止残缺场景进入渲染管线。

```mermaid
sequenceDiagram
participant OSG as "OSG Notify"
participant Handler as "OsgLogHandler"
participant Logger as "Logger : : osgNotify"
participant Writer as "Logger : : writeLine"
participant File as "QFile"
OSG->>Handler : notify(severity, message)
Handler->>Logger : osgNotify(severity, message)
Logger->>Logger : toSeverity / decodeOsgText
Logger->>Logger : isFatalOsgMessage?
alt 致命问题
Logger->>Logger : s_fatalOsgIssue = true
end
Logger->>Writer : writeLine(severityName, text)
Writer->>File : 追加写入
File-->>Writer : 成功/失败
```

**图表来源**
- [src/core/Logger.cpp:52-71](file://src/core/Logger.cpp#L52-L71)
- [src/core/Logger.cpp:74-84](file://src/core/Logger.cpp#L74-L84)
- [src/core/Logger.cpp:328-342](file://src/core/Logger.cpp#L328-L342)

**章节来源**
- [src/core/Logger.cpp:52-71](file://src/core/Logger.cpp#L52-L71)
- [src/core/Logger.cpp:328-342](file://src/core/Logger.cpp#L328-L342)

### 日志文件创建、轮转与清理策略

- **目录选择**：优先使用用户指定目录；为空时使用 `QStandardPaths::AppDataLocation/logs`；若不可写则回退到系统临时目录；两者都不可用时禁用文件日志，仅向 stderr 输出提示信息。
- **文件名**：固定为 `PicModelViewer.log`。
- **轮转阈值**：累计写入字节数达到 8 MB 时触发轮转。
- **轮转行为**：先关闭当前句柄，删除旧的 `.1` 文件，再将当前文件重命名为 `.1`，最后重新打开新文件继续追加写。
- **清理策略**：仅保留一个历史文件 `.1`，不实现多级归档或按时间清理。

```mermaid
flowchart TD
Init(["init()"]) --> ChooseDir["选择日志目录"]
ChooseDir --> CreateDir{"目录可写?"}
CreateDir --> |否| Fallback["回退到临时目录"]
Fallback --> StillFail{"仍不可写?"}
StillFail --> |是| Disable["禁用文件日志"]
StillFail --> |否| UseFallback["使用回退目录"]
CreateDir --> |是| UseUser["使用用户目录"]
UseUser --> RotateCheck["rotateIfNeeded()"]
UseFallback --> RotateCheck
Disable --> EndInit(["初始化完成"])
RotateCheck --> OpenFile["openLogFile()"]
OpenFile --> EndInit
Run(["运行期写入"]) --> Accumulate["累加已写字节"]
Accumulate --> Threshold{">= 8MB?"}
Threshold --> |是| Close["关闭句柄"]
Close --> Rename["重命名为 .1"]
Rename --> Reopen["重新打开新文件"]
Reopen --> Continue["继续追加写"]
Threshold --> |否| Continue
```

**图表来源**
- [src/core/Logger.cpp:115-149](file://src/core/Logger.cpp#L115-L149)
- [src/core/Logger.cpp:155-203](file://src/core/Logger.cpp#L155-L203)
- [src/core/Logger.cpp:290-300](file://src/core/Logger.cpp#L290-L300)

**章节来源**
- [src/core/Logger.cpp:115-149](file://src/core/Logger.cpp#L115-L149)
- [src/core/Logger.cpp:155-203](file://src/core/Logger.cpp#L155-L203)
- [src/core/Logger.cpp:290-300](file://src/core/Logger.cpp#L290-L300)

### 日志输出目标位置

- **控制台输出**：Qt 警告及以上级别同时输出到 `stderr`，便于终端调试。
- **文件输出**：默认写入 `PicModelViewer.log`，采用追加模式与常驻句柄，减少频繁 open/close 开销。
- **调试输出**：当无法创建日志目录时，向 stderr 输出“文件日志已禁用”的提示信息。
- **可插拔落盘器**：通过 `setSink()` 注入自定义回调，可将日志收集到内存、网络或测试断言；清空回调则恢复默认文件写入。

**章节来源**
- [src/core/Logger.cpp:87-113](file://src/core/Logger.cpp#L87-L113)
- [src/core/Logger.cpp:169-183](file://src/core/Logger.cpp#L169-L183)
- [src/core/Logger.cpp:242-261](file://src/core/Logger.cpp#L242-L261)

### 线程安全与错误恢复

- **互斥保护**：所有对共享状态的访问均通过 `QMutexLocker` 保护，包括 Sink 读取、文件写入与轮转。
- **回调解耦**：Sink 回调在锁外执行，避免回调内部再次写日志导致死锁。
- **写入失败恢复**：若 `QFile::write` 失败，关闭并释放句柄，下次写入时尝试重新打开；失败时静默丢弃，不影响主流程。
- **句柄复用**：常驻 `QFile` 句柄配合追加写，降低系统调用成本。

**章节来源**
- [src/core/Logger.cpp:248-301](file://src/core/Logger.cpp#L248-L301)

### 与 Qt 调试系统的集成方式

- **消息处理器安装**：`init()` 中通过 `qInstallMessageHandler` 安装自定义处理器，保存原处理器以便 `shutdown()` 恢复。
- **上下文信息**：处理器从 `QMessageLogContext` 提取源文件与行号，拼接到日志正文。
- **级别映射**：Qt 消息类型映射为内部级别，并按级别分发到 `warn/error/info`。
- **退出清理**：`shutdown()` 恢复原处理器，确保后续 Qt 消息行为不受影响。

**章节来源**
- [src/core/Logger.cpp:87-113](file://src/core/Logger.cpp#L87-L113)
- [src/core/Logger.cpp:205-235](file://src/core/Logger.cpp#L205-L235)

### 与 OSG 的集成方式

- **NotifyHandler 安装**：`init()` 中创建 `OsgLogHandler` 并设置为 OSG 通知处理器，保存原处理器以便恢复。
- **严重级别映射**：`toSeverity()` 将整数严重级别映射为 OSG 枚举，`severityName()` 生成日志标签。
- **文本解码**：`decodeOsgText()` 优先按 UTF-8 解码，出现替换字符时回退到本地编码，避免中文路径乱码。
- **致命问题标记**：对特定 OSG 警告设置原子布尔标记，供上层加载逻辑判断。

**章节来源**
- [src/core/Logger.cpp:52-71](file://src/core/Logger.cpp#L52-L71)
- [src/core/Logger.cpp:74-84](file://src/core/Logger.cpp#L74-L84)
- [src/core/Logger.cpp:328-342](file://src/core/Logger.cpp#L328-L342)

## 依赖关系分析

Logger 依赖 Qt 基础类型与 I/O 能力，以及 OSG 的通知系统。测试用例验证了 Sink 注入、文件追加写与行格式。

```mermaid
graph LR
LoggerH["Logger.h"] --> Qt["QString / QDateTime / QDir / QFile / QMutex / QThread / QStandardPaths"]
LoggerCpp["Logger.cpp"] --> OSG["osg::Notify / osg::NotifyHandler"]
LoggerCpp --> QtIO["QFile / QFileInfo / QStandardPaths"]
Tests["tst_logger.cpp"] --> LoggerH
Main["main.cpp"] --> LoggerH
```

**图表来源**
- [src/core/Logger.h:1-43](file://src/core/Logger.h#L1-L43)
- [src/core/Logger.cpp:1-17](file://src/core/Logger.cpp#L1-L17)
- [tests/tst_logger.cpp:1-87](file://tests/tst_logger.cpp#L1-L87)
- [src/main.cpp:42-65](file://src/main.cpp#L42-L65)

**章节来源**
- [src/core/Logger.h:1-43](file://src/core/Logger.h#L1-L43)
- [src/core/Logger.cpp:1-17](file://src/core/Logger.cpp#L1-L17)
- [tests/tst_logger.cpp:1-87](file://tests/tst_logger.cpp#L1-L87)
- [src/main.cpp:42-65](file://src/main.cpp#L42-L65)

## 性能考量

- **常驻句柄**：避免每行日志重复 open/close，显著降低系统调用开销。
- **追加写**：使用 `QIODevice::Append`，保证顺序追加且无需随机定位。
- **运行期轮转**：累计字节数达到阈值时关闭、重命名、重开，避免大文件持续增长。
- **锁粒度**：互斥锁仅保护共享状态，Sink 回调在锁外执行，减少临界区长度。
- **失败快速返回**：文件写入失败时关闭句柄并置空，下次写入再尝试打开，避免阻塞主流程。
- **日志量控制**：建议在高吞吐场景下适当提高阈值或在上层过滤低级别日志，以减少磁盘压力。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南

- **日志未生成**：检查日志目录是否可写；若不可写，Logger 会禁用文件日志并向 stderr 输出提示。确认 `init()` 是否被调用。
- **日志丢失**：若 `QFile::write` 失败，句柄会被释放，下次写入尝试重新打开；若始终失败，日志将被静默丢弃。检查磁盘空间与权限。
- **轮转异常**：轮转会删除旧的 `.1` 文件并重命名当前文件。若重命名失败，可能因文件被占用或权限不足。
- **中文路径乱码**：OSG 消息混合 UTF-8 与本地编码，Logger 已做解码回退；若仍有乱码，检查上游消息编码。
- **致命问题误报**：仅当 OSG 警告及以上且消息包含特定关键字时设置标记。可通过 `fatalOsgIssueDetected()` 查询并在加载后清除。

**章节来源**
- [src/core/Logger.cpp:169-183](file://src/core/Logger.cpp#L169-L183)
- [src/core/Logger.cpp:279-300](file://src/core/Logger.cpp#L279-L300)
- [src/core/Logger.cpp:318-342](file://src/core/Logger.cpp#L318-L342)

## 结论

Logger 提供了统一的日志抽象，覆盖 Qt 消息、OSG 通知与业务日志，具备线程安全、可插拔落盘器、自动轮转与错误恢复能力。其设计在保证诊断能力的同时，尽量避免对主流程造成干扰。对于高吞吐场景，建议结合业务需求调整日志级别与轮转阈值，并充分利用 Sink 机制将日志路由到合适的后端。

[本节为总结性内容，不直接分析具体文件]

## 附录：常用操作与示例路径

- **初始化日志系统**：在应用启动阶段调用 `Logger::init()`，传入偏好设置中的日志目录；若为空则使用默认位置。参考路径：[src/main.cpp:42-65](file://src/main.cpp#L42-L65)。
- **记录不同级别日志**：使用 `Logger::info()`、`Logger::warn()`、`Logger::error()` 写入对应级别。参考路径：[src/core/Logger.cpp:303-316](file://src/core/Logger.cpp#L303-L316)。
- **配置日志级别与输出格式**：通过 Qt 消息处理器映射级别；行格式包含时间戳、级别与线程 id。参考路径：[src/core/Logger.cpp:87-113](file://src/core/Logger.cpp#L87-L113)、[src/core/Logger.cpp:271-277](file://src/core/Logger.cpp#L271-L277)。
- **注入自定义落盘器**：调用 `Logger::setSink()` 注入回调，清空回调恢复默认文件写入。参考路径：[src/core/Logger.cpp:242-261](file://src/core/Logger.cpp#L242-L261)。
- **获取日志文件路径**：调用 `Logger::logFilePath()` 获取当前日志文件路径。参考路径：[src/core/Logger.cpp:237-240](file://src/core/Logger.cpp#L237-L240)。
- **与 OSG 集成**：`init()` 自动安装 OSG NotifyHandler；可通过 `fatalOsgIssueDetected()` 查询致命问题标记。参考路径：[src/core/Logger.cpp:195-203](file://src/core/Logger.cpp#L195-L203)、[src/core/Logger.cpp:318-342](file://src/core/Logger.cpp#L318-L342)。
- **测试日志行为**：参考测试用例验证 Sink 接收、文件追加写与行格式。参考路径：[tests/tst_logger.cpp:22-83](file://tests/tst_logger.cpp#L22-L83)。

**章节来源**
- [src/main.cpp:42-65](file://src/main.cpp#L42-L65)
- [src/core/Logger.cpp:237-316](file://src/core/Logger.cpp#L237-L316)
- [tests/tst_logger.cpp:22-83](file://tests/tst_logger.cpp#L22-L83)