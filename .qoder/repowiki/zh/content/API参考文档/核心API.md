# 核心API

<cite>
**本文引用的文件**   
- [FormatRegistry.h](file://src/core/FormatRegistry.h)
- [FormatRegistry.cpp](file://src/core/FormatRegistry.cpp)
- [SettingsService.h](file://src/core/SettingsService.h)
- [SettingsService.cpp](file://src/core/SettingsService.cpp)
- [I18nManager.h](file://src/core/I18nManager.h)
- [I18nManager.cpp](file://src/core/I18nManager.cpp)
- [Logger.h](file://src/core/Logger.h)
- [Logger.cpp](file://src/core/Logger.cpp)
- [PathUtils.h](file://src/core/PathUtils.h)
- [PathUtils.cpp](file://src/core/PathUtils.cpp)
</cite>

## 目录

1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能注意事项](#性能注意事项)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)

## 简介

本文面向 PicModelViewerTool 的核心 API，聚焦以下五个关键子系统：

- FormatRegistry：格式注册表，集中管理扩展名、文件类别、加载器与过滤器。
- SettingsService：设置服务，负责配置读写、默认值与窗口布局持久化。
- I18nManager：国际化管理，负责语言切换与翻译资源加载。
- Logger：日志系统，统一 Qt 与 OSG 输出，支持落盘、轮转与可插拔 Sink。
- PathUtils：路径工具，提供输出路径生成、目录创建与编码转换。

文档为每个类提供公共方法签名、参数说明、返回值类型、使用示例、错误处理策略与最佳实践，帮助开发者快速、安全地集成这些能力。

## 项目结构

核心 API 位于 src/core 目录，按职责划分为独立模块：

```mermaid
graph TB
subgraph "核心模块"
FR["FormatRegistry<br/>格式注册表"]
SS["SettingsService<br/>设置服务"]
I18N["I18nManager<br/>国际化管理"]
LOG["Logger<br/>日志系统"]
PU["PathUtils<br/>路径工具"]
end
subgraph "上层调用方"
UI["UI 层<br/>对话框/菜单/视图"]
LOAD["加载器<br/>模型/栅格/矢量"]
CONV["转换器<br/>批量转换"]
end
UI --> FR
UI --> SS
UI --> I18N
UI --> LOG
UI --> PU
LOAD --> FR
LOAD --> PU
LOAD --> LOG
CONV --> FR
CONV --> PU
CONV --> LOG
```

**图表来源**
- [FormatRegistry.h:28-72](file://src/core/FormatRegistry.h#L28-L72)
- [SettingsService.h:10-51](file://src/core/SettingsService.h#L10-L51)
- [I18nManager.h:8-41](file://src/core/I18nManager.h#L8-L41)
- [Logger.h:9-42](file://src/core/Logger.h#L9-L42)
- [PathUtils.h:9-26](file://src/core/PathUtils.h#L9-L26)

**章节来源**
- [FormatRegistry.h:1-73](file://src/core/FormatRegistry.h#L1-L73)
- [SettingsService.h:1-52](file://src/core/SettingsService.h#L1-L52)
- [I18nManager.h:1-42](file://src/core/I18nManager.h#L1-L42)
- [Logger.h:1-43](file://src/core/Logger.h#L1-L43)
- [PathUtils.h:1-27](file://src/core/PathUtils.h#L1-L27)

## 核心组件

本节概述各核心类的职责与对外接口边界：

- FormatRegistry：以静态 API 暴露文件格式知识，包括类别判定、扩展名集合、打开/导入/导出过滤器与标签。
- SettingsService：以静态 API 提供应用设置读写，包含最近文件、主题、撤销步数、日志目录、按需渲染、目录记忆与窗口布局。
- I18nManager：单例管理器，提供语言枚举、当前语言查询、系统语言推断、语言切换与翻译加载。
- Logger：线程安全的日志系统，支持初始化、关闭、Sink 注入、级别写入、OSG 通知桥接与致命问题标记。
- PathUtils：命名空间工具集，提供输出路径生成、父目录确保、非 ASCII 检测与本地/UTF-8 编码转换。

**章节来源**
- [FormatRegistry.cpp:1-307](file://src/core/FormatRegistry.cpp#L1-L307)
- [SettingsService.cpp:1-183](file://src/core/SettingsService.cpp#L1-L183)
- [I18nManager.cpp:1-83](file://src/core/I18nManager.cpp#L1-L83)
- [Logger.cpp:1-343](file://src/core/Logger.cpp#L1-L343)
- [PathUtils.cpp:1-46](file://src/core/PathUtils.cpp#L1-L46)

## 架构总览

核心 API 的交互关系如下：

```mermaid
sequenceDiagram
participant App as "应用程序"
participant I18N as "I18nManager"
participant SS as "SettingsService"
participant LOG as "Logger"
participant FR as "FormatRegistry"
participant PU as "PathUtils"
App->>SS : initialize()
App->>LOG : init(logDir)
App->>I18N : instance().setLanguage(systemLanguage())
App->>FR : allSupportedFilter() / categoryOf(path)
App->>PU : outputPathFor(input, dir, ext)
App->>LOG : info/warn/error(message)
App->>SS : saveWindow(window) / setLastDirectory(kind, dir)
```

**图表来源**
- [SettingsService.cpp:35-39](file://src/core/SettingsService.cpp#L35-L39)
- [Logger.cpp:155-203](file://src/core/Logger.cpp#L155-L203)
- [I18nManager.cpp:22-30](file://src/core/I18nManager.cpp#L22-L30)
- [FormatRegistry.cpp:216-240](file://src/core/FormatRegistry.cpp#L216-L240)
- [PathUtils.cpp:9-16](file://src/core/PathUtils.cpp#L9-L16)

## 详细组件分析

### FormatRegistry（格式注册表）

#### 设计要点

- 单一事实来源：扩展名、类别、加载器集中在内部表，新增格式只需追加一行。
- 类别优先级：Vector > Raster > Image > Model，用于同一扩展名多归属时的决策。
- 过滤器生成：统一生成打开对话框、导入对话框与批量转换输出的过滤器。
- 导出候选：OSG 与 Assimp 的导出格式在编译期列出，运行时由转换器二次筛选。

#### 数据结构与复杂度

- FileCategory：文件类别枚举，决定加载器与批量转换 Tab。
- FormatEntry：单个格式的注册信息，包含扩展名、类别、加载器与是否可导入。
- entries()：返回只读条目表，构建一次后缓存。
- importExtensions(category)：过滤并排序，时间复杂度 O(N)。
- allExtensions()：去重并排序，时间复杂度 O(N log N)。
- globPatterns(group)：基于扩展名生成 "*.ext" 模式列表。

#### 公共方法签名与语义

- entries()：返回全量格式条目常量引用。
- categoryOf(extensionOrPath)：根据扩展名或路径解析类别。
- isSupported(extensionOrPath)：是否受支持（非 Unknown）。
- isModel/isImage/isRaster/isVector：类别判定便捷方法。
- importExtensions(category)：指定类别的可导入扩展名（小写、无点、已排序）。
- importExtensionsByLoader(loader)：模型格式按加载器细分。
- allExtensions()：全部扩展名并集（小写、无点、已排序）。
- globPatterns(category)：打开对话框模式列表。
- groupFilter(category)：分组过滤器字符串。
- allSupportedFilter()：完整过滤器字符串。
- importableFilter()：导入对话框过滤器。
- imageExportFormats()：图片导出候选。
- osgExportFormats()：OSG 导出候选。
- assimpExportFormats()：Assimp 导出候选。
- modelExportFormats()：模型导出候选合并。
- categoryLabel(category)：类别显示标签。

#### 使用示例

- 打开文件对话框：调用 allSupportedFilter() 或 groupFilter(Model/Image/Raster/Vector) 作为过滤器。
- 拖放分发：调用 categoryOf(path) 选择加载器。
- 批量转换输入过滤：调用 importExtensions(category) 与 importExtensionsByLoader("OSG"/"Assimp")。
- 批量转换输出：调用 imageExportFormats()、osgExportFormats()、assimpExportFormats()、modelExportFormats()。

#### 错误处理与最佳实践

- 空扩展名或未知类别返回 Unknown，调用方应拒绝打开或给出提示。
- 过滤器为空时返回空字符串，避免无效对话框。
- 导出格式仅为编译期候选，实际可用需由转换器按插件与导出器二次筛选。
- 优先使用 categoryOf 而非硬编码扩展名判断，保持扩展名来源唯一。

```mermaid
flowchart TD
Start(["categoryOf 入口"]) --> Clean["cleanExtension 规范化扩展名"]
Clean --> Empty{"扩展名为空?"}
Empty --> |是| ReturnUnknown["返回 Unknown"]
Empty --> |否| Scan["扫描条目表记录类别存在性"]
Scan --> Priority{"按 Vector > Raster > Image > Model 优先级"}
Priority --> Resolve["返回最高优先级类别"]
Resolve --> End(["结束"])
```

**图表来源**
- [FormatRegistry.cpp:69-94](file://src/core/FormatRegistry.cpp#L69-L94)
- [FormatRegistry.cpp:100-113](file://src/core/FormatRegistry.cpp#L100-L113)

**章节来源**
- [FormatRegistry.h:8-72](file://src/core/FormatRegistry.h#L8-L72)
- [FormatRegistry.cpp:11-307](file://src/core/FormatRegistry.cpp#L11-L307)

### SettingsService（设置服务）

#### 设计要点

- 组织名与应用名集中定义，避免各处硬编码字符串。
- 所有键通过 key(name) 生成，保证一致性。
- 窗口状态带版本控制，旧版不可信数据会被丢弃。
- 数值型设置带范围约束，防止非法值导致内存或体验问题。

#### 公共方法签名与语义

- initialize()：设置组织名与应用名。
- recentFiles()/setRecentFiles(files)：最近文件列表读写。
- theme()/setTheme(theme)：主题整型值读写。
- undoLimit()/setUndoLimit(steps)：撤销步数上限，默认 100，范围 5~1000。
- maxRecentFiles()/setMaxRecentFiles(count)：最近文件条数，默认 10，范围 0~50。
- logDirectory()/setLogDirectory(dir)：日志目录，空串表示默认位置。
- onDemandRendering()/setOnDemandRendering(enabled)：按需渲染开关。
- lastDirectory(kind)/setLastDirectory(kind, dir)：目录记忆，空串清除。
- restoreWindow(window)/saveWindow(window)：窗口几何与 Dock 布局恢复/保存。
- clear()：清空所有设置。

#### 使用示例

- 启动时调用 initialize() 与 settingsService::restoreWindow(mainWindow)。
- 用户修改主题/撤销步数/最近文件条数后调用对应 setter。
- 退出时调用 saveWindow(mainWindow) 与 setRecentFiles(list)。
- 打开文件后调用 setLastDirectory(kind, dir) 记住目录。

#### 错误处理与最佳实践

- 数值型 setter 使用 qBound 限制范围，读取时也做边界保护。
- 窗口状态版本不匹配时删除旧 State，避免访问已释放控件。
- 空目录会移除对应键，避免下次弹回失效目录。
- 同步写入后立即 sync()，保证持久化及时生效。

```mermaid
classDiagram
class SettingsService {
+initialize() void
+recentFiles() QStringList
+setRecentFiles(files) void
+theme() int
+setTheme(theme) void
+undoLimit() int
+setUndoLimit(steps) void
+maxRecentFiles() int
+setMaxRecentFiles(count) void
+logDirectory() QString
+setLogDirectory(dir) void
+onDemandRendering() bool
+setOnDemandRendering(enabled) void
+lastDirectory(kind) QString
+setLastDirectory(kind, dir) void
+restoreWindow(window) void
+saveWindow(window) void
+clear() void
-key(name) QString
}
```

**图表来源**
- [SettingsService.h:10-51](file://src/core/SettingsService.h#L10-L51)

**章节来源**
- [SettingsService.h:1-52](file://src/core/SettingsService.h#L1-L52)
- [SettingsService.cpp:10-183](file://src/core/SettingsService.cpp#L10-L183)

### I18nManager（国际化管理）

#### 设计要点

- 单例模式，全局唯一实例。
- 语言枚举包含中文与英文，默认中文。
- 切换语言时卸载旧翻译器并安装新翻译器，发出 languageChanged 信号。
- 系统语言推断基于 QLocale，zh 前缀映射为中文。

#### 公共方法签名与语义

- instance()：获取单例引用。
- setLanguage(lang)：设置语言，触发翻译加载与信号。
- currentLanguage()：当前语言枚举。
- languageName(lang)：语言名称字符串。
- currentLanguageName()：当前语言名称。
- systemLanguage()：系统语言推断。

#### 使用示例

- 启动时调用 I18nManager::instance().setLanguage(I18nManager::systemLanguage())。
- 监听 languageChanged 信号以刷新界面文本。
- 在 UI 中显示当前语言名称时使用 currentLanguageName()。

#### 错误处理与最佳实践

- 若翻译文件未找到，loadTranslation 不会安装翻译器，界面保持默认语言。
- 首次加载允许从默认中文切换到其他语言。
- 语言名称硬编码为“中文”“English”，如需更多语言可扩展枚举与 switch。

```mermaid
stateDiagram-v2
[*] --> DefaultChinese
DefaultChinese --> Loading : "setLanguage(English)"
Loading --> Installed : "translator.load 成功"
Loading --> DefaultChinese : "translator.load 失败"
Installed --> Uninstalling : "setLanguage(Chinese)"
Uninstalling --> DefaultChinese : "removeTranslator"
```

**图表来源**
- [I18nManager.cpp:22-56](file://src/core/I18nManager.cpp#L22-L56)

**章节来源**
- [I18nManager.h:8-41](file://src/core/I18nManager.h#L8-L41)
- [I18nManager.cpp:1-83](file://src/core/I18nManager.cpp#L1-L83)

### Logger（日志系统）

#### 设计要点

- 统一 Qt 消息与 OSG Notify 输出到文件。
- 支持 Sink 注入，便于测试或嵌入场景收集日志。
- 自动文件轮转，超过阈值关闭句柄、改名、重开。
- 线程安全，使用互斥锁保护文件句柄与 Sink。
- 检测 OSG 致命问题，阻止残缺场景进入渲染管线。

#### 公共方法签名与语义

- init(logDir)：安装 Qt 消息处理器与 OSG NotifyHandler，创建日志目录与文件。
- shutdown()：恢复原处理器，释放资源。
- logFilePath()：当前日志文件路径。
- setSink(sink)：注入自定义 Sink。
- info/warn/error(message)：线程安全追加写日志。
- fatalOsgIssueDetected()：是否检测到 OSG 致命问题。
- clearFatalOsgIssue()：清除致命问题标记。
- osgNotify(severity, message)：供 OSG NotifyHandler 转发。

#### 使用示例

- 应用启动时调用 Logger::init(logDir)，传入空串则使用默认目录。
- 业务代码中根据需要调用 info/warn/error。
- 测试中通过 setSink 将日志收集到内存。
- 加载完成后检查 fatalOsgIssueDetected()，必要时中止渲染。

#### 错误处理与最佳实践

- 日志目录不可写时退回临时目录；两者都不可用时禁用文件日志，不影响主流程。
- 写失败时关闭句柄，下次写入重新打开，避免静默丢失。
- 轮转逻辑先关句柄再改名再重开，避免句柄无法处理重命名。
- 注入 Sink 时在锁外调用，防止死锁。
- OSG 消息解码先 UTF-8，出现替换字符再回退本地编码，避免中文乱码。

```mermaid
flowchart TD
Init(["init(logDir)"]) --> ChooseDir["选择日志目录"]
ChooseDir --> CreateDir{"目录可写?"}
CreateDir --> |否| Fallback["尝试临时目录"]
Fallback --> OpenFile["openLogFile 追加打开"]
CreateDir --> |是| OpenFile
OpenFile --> InstallHandlers["安装 Qt 与 OSG 处理器"]
InstallHandlers --> Ready(["就绪"])
Write(["info/warn/error"]) --> HasSink{"有 Sink?"}
HasSink --> |是| CallSink["调用 Sink 回调"]
HasSink --> |否| Lock["加锁"]
Lock --> OpenIfNeed{"文件句柄有效?"}
OpenIfNeed --> |否| Reopen["重新打开文件"]
OpenIfNeed --> |是| Append["写入行"]
Append --> Rotate{"达到阈值?"}
Rotate --> |是| CloseRenameReopen["关闭/改名/重开"]
Rotate --> |否| Done(["完成"])
CloseRenameReopen --> Done
```

**图表来源**
- [Logger.cpp:155-203](file://src/core/Logger.cpp#L155-L203)
- [Logger.cpp:248-301](file://src/core/Logger.cpp#L248-L301)

**章节来源**
- [Logger.h:9-42](file://src/core/Logger.h#L9-L42)
- [Logger.cpp:1-343](file://src/core/Logger.cpp#L1-L343)

### PathUtils（路径工具）

#### 设计要点

- 输出路径生成遵循 <outputDir>/<inputBaseName>.<outputExt>。
- 确保父目录存在，失败返回 false。
- 非 ASCII 检测用于中文路径探测。
- 第三方库编码适配：OSG 用本地 8bit，Assimp/GDAL 用 UTF-8。

#### 公共方法签名与语义

- outputPathFor(inputPath, outputDir, outputExt)：生成输出路径。
- ensureParentDirectory(filePath)：确保父目录存在。
- containsNonAscii(text)：是否含非 ASCII 字符。
- toLocal8Bit(text)：转换为本地 8bit std::string。
- toUtf8(text)：转换为 UTF-8 std::string。

#### 使用示例

- 批量转换输出：调用 outputPathFor(input, outDir, ext) 计算目标路径。
- 写盘前调用 ensureParentDirectory(outputPath) 确保目录存在。
- 对中文路径调用 containsNonAscii 决定是否使用本地编码。
- 传给 OSG 时用 toLocal8Bit，传给 Assimp/GDAL 时用 toUtf8。

#### 错误处理与最佳实践

- outputPathFor 会自动去除输出扩展名前导点并转为小写。
- ensureParentDirectory 在目录已存在时直接返回 true。
- 编码转换需区分第三方库要求，避免混用导致 write error 或 file not found。

```mermaid
flowchart TD
Start(["outputPathFor"]) --> Info["QFileInfo 提取基础名"]
Info --> ExtClean["清理扩展名前导点并小写"]
ExtClean --> Join["拼接 outputDir 与 baseName.ext"]
Join --> End(["返回输出路径"])
```

**图表来源**
- [PathUtils.cpp:9-16](file://src/core/PathUtils.cpp#L9-L16)

**章节来源**
- [PathUtils.h:9-26](file://src/core/PathUtils.h#L9-L26)
- [PathUtils.cpp:1-46](file://src/core/PathUtils.cpp#L1-L46)

## 依赖关系分析

核心 API 之间的依赖关系如下：

```mermaid
graph LR
FR["FormatRegistry"] --> QT["Qt 核心"]
SS["SettingsService"] --> QT
I18N["I18nManager"] --> QT
LOG["Logger"] --> QT
LOG --> OSG["OSG Notify"]
PU["PathUtils"] --> QT
UI["UI 层"] --> FR
UI --> SS
UI --> I18N
UI --> LOG
UI --> PU
LOAD["加载器"] --> FR
LOAD --> PU
LOAD --> LOG
CONV["转换器"] --> FR
CONV --> PU
CONV --> LOG
```

**图表来源**
- [FormatRegistry.cpp:1-10](file://src/core/FormatRegistry.cpp#L1-L10)
- [SettingsService.cpp:1-9](file://src/core/SettingsService.cpp#L1-L9)
- [I18nManager.cpp:1-6](file://src/core/I18nManager.cpp#L1-L6)
- [Logger.cpp:1-17](file://src/core/Logger.cpp#L1-L17)
- [PathUtils.cpp:1-5](file://src/core/PathUtils.cpp#L1-L5)

**章节来源**
- [FormatRegistry.cpp:1-307](file://src/core/FormatRegistry.cpp#L1-L307)
- [SettingsService.cpp:1-183](file://src/core/SettingsService.cpp#L1-L183)
- [I18nManager.cpp:1-83](file://src/core/I18nManager.cpp#L1-L83)
- [Logger.cpp:1-343](file://src/core/Logger.cpp#L1-L343)
- [PathUtils.cpp:1-46](file://src/core/PathUtils.cpp#L1-L46)

## 性能注意事项

- FormatRegistry：entries() 一次性构建并缓存，频繁查询成本低；allExtensions() 与 importExtensions() 涉及排序，建议在 UI 初始化或菜单构建时调用。
- SettingsService：每次读写都会创建 QSettings 对象并 sync()，避免在热路径中频繁调用；批量更新后可考虑减少 sync 次数。
- I18nManager：语言切换会卸载/安装翻译器，应在用户显式切换时调用，不要在每帧刷新。
- Logger：文件写入加锁，避免高频日志造成阻塞；合理设置日志级别，避免 INFO 过多影响性能。
- PathUtils：路径操作轻量，适合在转换循环中使用；编码转换仅在有中文路径时进行。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南

- 打开文件无响应：检查 FormatRegistry::isSupported 与 categoryOf 返回值，确认扩展名是否在 entries 中。
- 过滤器为空：groupFilter 返回空字符串时，UI 应降级为 allSupportedFilter 或 All Files。
- 设置未持久化：确认 SettingsService::sync 被调用，且键名正确；窗口状态版本不匹配时会删除旧 State。
- 翻译未生效：检查 I18nManager::loadTranslation 是否成功加载 .qm 文件；未找到时不会安装翻译器。
- 日志缺失：检查 Logger::init 的目录是否可写；不可写时退回临时目录；写失败会关闭句柄并跳过后续写入。
- 中文路径乱码：使用 PathUtils::containsNonAscii 判断，并按第三方库要求选择 toLocal8Bit 或 toUtf8。
- OSG 致命问题：Logger::fatalOsgIssueDetected 为真时，加载器应阻止场景进入渲染管线。

**章节来源**
- [FormatRegistry.cpp:120-148](file://src/core/FormatRegistry.cpp#L120-L148)
- [SettingsService.cpp:136-175](file://src/core/SettingsService.cpp#L136-L175)
- [I18nManager.cpp:32-56](file://src/core/I18nManager.cpp#L32-L56)
- [Logger.cpp:155-203](file://src/core/Logger.cpp#L155-L203)
- [Logger.cpp:318-342](file://src/core/Logger.cpp#L318-L342)
- [PathUtils.cpp:25-43](file://src/core/PathUtils.cpp#L25-L43)

## 结论

PicModelViewerTool 的核心 API 围绕格式注册、设置持久化、国际化、日志与路径工具展开，形成清晰的分层与职责边界。开发者应：

- 统一通过 FormatRegistry 管理扩展名与过滤器，避免散落硬编码。
- 通过 SettingsService 集中读写配置，注意范围约束与版本兼容。
- 使用 I18nManager 管理语言切换，监听信号刷新界面。
- 使用 Logger 统一输出，结合 Sink 与轮转提升可诊断性。
- 使用 PathUtils 处理路径与编码，区分第三方库要求。

遵循上述最佳实践与错误处理策略，可显著提升应用的稳定性与可维护性。

[本节为总结，不直接分析具体文件]