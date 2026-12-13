# 国际化管理 (I18nManager)

<cite>
**本文引用的文件**   
- [src/core/I18nManager.h](file://src/core/I18nManager.h)
- [src/core/I18nManager.cpp](file://src/core/I18nManager.cpp)
- [src/ui/MainWindowRetranslate.cpp](file://src/ui/MainWindowRetranslate.cpp)
- [translations/ModelViewer_en.ts](file://translations/ModelViewer_en.ts)
- [translations/ModelViewer_zh_CN.ts](file://translations/ModelViewer_zh_CN.ts)
</cite>

## 目录
1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能考虑](#性能考虑)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：常用操作与最佳实践](#附录：常用操作与最佳实践)

## 简介
本技术文档围绕 I18nManager 国际化管理器，系统阐述多语言支持在应用中的实现机制。内容涵盖翻译文件的加载、缓存与切换逻辑；翻译资源组织与命名规范（.ts 源文件与 .qm 编译文件）；运行时语言切换的文本替换与界面更新策略；以及新增语言、动态切换语言、获取本地化文本等常见用法。同时说明与 Qt Translation 系统的集成方式与性能优化要点。

## 项目结构
I18nManager 位于核心层，负责全局语言状态、翻译加载与卸载、系统语言探测；UI 层通过 MainWindow 的重译流程响应语言变化事件，完成菜单、工具栏、停靠面板等界面的文本刷新。翻译资源以 .ts 为源文件，经 lupdate/lrelease 生成 .qm 后由资源系统打包进应用，I18nManager 从资源路径加载对应语言的 .qm。

```mermaid
graph TB
subgraph "核心层"
I18n["I18nManager<br/>单例/语言状态/翻译加载"]
end
subgraph "UI 层"
MW["MainWindow<br/>菜单/工具栏/停靠面板"]
Retrans["MainWindowRetranslate<br/>LanguageChange 重译"]
end
subgraph "翻译资源"
TS_EN["ModelViewer_en.ts"]
TS_ZH["ModelViewer_zh_CN.ts"]
QM_EN[":/translations/ModelViewer_en.qm"]
QM_ZH[":/translations/ModelViewer_zh_CN.qm"]
end
I18n --> |installTranslator/removeTranslator| MW
MW --> |QEvent::LanguageChange| Retrans
I18n --> |load(qm)| QM_EN
I18n --> |load(qm)| QM_ZH
TS_EN --> |lrelease| QM_EN
TS_ZH --> |lrelease| QM_ZH
```

**图表来源**
- [src/core/I18nManager.cpp:32-56](file://src/core/I18nManager.cpp#L32-L56)
- [src/ui/MainWindowRetranslate.cpp:16-210](file://src/ui/MainWindowRetranslate.cpp#L16-L210)
- [translations/ModelViewer_en.ts:1-10](file://translations/ModelViewer_en.ts#L1-L10)
- [translations/ModelViewer_zh_CN.ts:1-10](file://translations/ModelViewer_zh_CN.ts#L1-L10)

**章节来源**
- [src/core/I18nManager.h:1-42](file://src/core/I18nManager.h#L1-L42)
- [src/core/I18nManager.cpp:1-83](file://src/core/I18nManager.cpp#L1-L83)
- [src/ui/MainWindowRetranslate.cpp:1-218](file://src/ui/MainWindowRetranslate.cpp#L1-L218)
- [translations/ModelViewer_en.ts:1-800](file://translations/ModelViewer_en.ts#L1-L800)
- [translations/ModelViewer_zh_CN.ts:1-800](file://translations/ModelViewer_zh_CN.ts#L1-L800)

## 核心组件
- I18nManager：提供单例访问、当前语言设置、系统语言探测、语言名称查询、翻译加载与卸载、语言变更信号。
- MainWindowRetranslate：处理 LanguageChange 事件，统一刷新菜单、工具栏、停靠面板、状态栏等 UI 文本。
- 翻译资源：.ts 源文件包含 source 与 translation 对，经 lrelease 生成 .qm 二进制资源，供 QTranslator 加载。

关键职责划分：
- I18nManager 专注“语言状态 + 翻译资源生命周期管理”。
- UI 层专注“界面文本刷新”，通过 Qt 的 LanguageChange 事件自动触发。

**章节来源**
- [src/core/I18nManager.h:8-41](file://src/core/I18nManager.h#L8-L41)
- [src/core/I18nManager.cpp:22-56](file://src/core/I18nManager.cpp#L22-L56)
- [src/ui/MainWindowRetranslate.cpp:16-210](file://src/ui/MainWindowRetranslate.cpp#L16-L210)

## 架构总览
I18nManager 作为全局单例，维护当前语言与一个 QTranslator 实例。切换语言时，先移除旧翻译器，再加载新语言的 .qm 并安装到 QApplication。Qt 在安装/移除翻译器时会向所有 QObject 发送 LanguageChange 事件，UI 层在 changeEvent 中捕获该事件并重译界面文本。

```mermaid
sequenceDiagram
participant User as "用户"
participant UI as "MainWindow"
participant I18n as "I18nManager"
participant App as "QApplication"
participant Trans as "QTranslator"
User->>UI : 选择语言菜单项
UI->>I18n : setLanguage(Chinese/English)
I18n->>I18n : removeCurrentTranslator()
I18n->>Trans : load(" : /translations/ModelViewer_<lang>.qm")
Trans-->>I18n : 成功/失败
I18n->>App : installTranslator(&Trans)
I18n-->>UI : emit languageChanged(lang)
App-->>UI : QEvent : : LanguageChange
UI->>UI : changeEvent 重译菜单/工具栏/停靠面板
```

**图表来源**
- [src/core/I18nManager.cpp:22-56](file://src/core/I18nManager.cpp#L22-L56)
- [src/ui/MainWindowRetranslate.cpp:16-210](file://src/ui/MainWindowRetranslate.cpp#L16-L210)

## 详细组件分析

### I18nManager 类设计
- 单例模式：静态 instance() 保证全局唯一。
- 语言枚举：Chinese、English。
- 公共接口：setLanguage、currentLanguage、languageName、currentLanguageName、systemLanguage。
- 内部方法：loadTranslation、removeCurrentTranslator。
- 成员：QTranslator m_translator、Language m_currentLanguage。
- 信号：languageChanged(newLanguage)。

```mermaid
classDiagram
class I18nManager {
+instance() I18nManager&
+setLanguage(lang) void
+currentLanguage() Language
+languageName(lang) QString
+currentLanguageName() QString
+systemLanguage() Language
-loadTranslation(lang) void
-removeCurrentTranslator() void
-m_translator : QTranslator
-m_currentLanguage : Language
<<QObject>>
}
```

**图表来源**
- [src/core/I18nManager.h:8-41](file://src/core/I18nManager.h#L8-L41)

**章节来源**
- [src/core/I18nManager.h:1-42](file://src/core/I18nManager.h#L1-L42)
- [src/core/I18nManager.cpp:7-83](file://src/core/I18nManager.cpp#L7-L83)

### 翻译文件组织与命名规范
- 源文件：translations/ModelViewer_en.ts、translations/ModelViewer_zh_CN.ts。
- 编译产物：ModelViewer_en.qm、ModelViewer_zh_CN.qm（由 lrelease 生成）。
- 资源路径：:/translations/ModelViewer_en.qm、:/translations/ModelViewer_zh_CN.qm。
- 上下文：每个 <context> 对应一个 UI 类或模块名（如 BatchConvertDialog、FormatRegistry、ImageConverter、MainWindow），便于按模块定位消息。
- 消息键：source 为代码中的 tr("...") 字符串，translation 为目标语言文本。

```mermaid
flowchart TD
Start(["开始"]) --> AddSource["在代码中使用 tr(\"...\")"]
AddSource --> RunLUpdate["运行 lupdate 生成/更新 .ts"]
RunLUpdate --> Translate["翻译 .ts 中的 translation 字段"]
Translate --> RunLRelease["运行 lrelease 生成 .qm"]
RunLRelease --> PackResource["将 .qm 加入资源系统"]
PackResource --> LoadQM["I18nManager.loadTranslation 加载对应 .qm"]
LoadQM --> InstallTrans["QApplication.installTranslator"]
InstallTrans --> End(["完成"])
```

**图表来源**
- [translations/ModelViewer_en.ts:1-10](file://translations/ModelViewer_en.ts#L1-L10)
- [translations/ModelViewer_zh_CN.ts:1-10](file://translations/ModelViewer_zh_CN.ts#L1-L10)
- [src/core/I18nManager.cpp:32-56](file://src/core/I18nManager.cpp#L32-L56)

**章节来源**
- [translations/ModelViewer_en.ts:1-800](file://translations/ModelViewer_en.ts#L1-L800)
- [translations/ModelViewer_zh_CN.ts:1-800](file://translations/ModelViewer_zh_CN.ts#L1-L800)

### 运行时语言切换与界面更新
- 切换入口：调用 I18nManager::setLanguage(lang)。
- 内部流程：
  - 若当前语言等于目标语言且非默认中文，直接返回（避免重复加载）。
  - 更新 m_currentLanguage。
  - 调用 loadTranslation(lang)：移除当前翻译器，根据 lang 选择 qm 路径，加载成功后安装到 QApplication。
  - 发出 languageChanged 信号。
- 界面更新：
  - QApplication 在安装/移除翻译器时自动向所有 QObject 发送 QEvent::LanguageChange。
  - MainWindow::changeEvent 捕获该事件，遍历菜单、动作、停靠面板、状态栏等，使用 tr(...) 重新设置文本。
  - 部分 UI 组件（如 Dock、欢迎页）各自实现 retranslateUI 或 changeEvent 处理。

```mermaid
sequenceDiagram
participant Caller as "调用方"
participant I18n as "I18nManager"
participant App as "QApplication"
participant MW as "MainWindow"
Caller->>I18n : setLanguage(lang)
I18n->>I18n : removeCurrentTranslator()
I18n->>I18n : loadTranslation(lang)
I18n->>App : installTranslator(&m_translator)
I18n-->>Caller : emit languageChanged(lang)
App-->>MW : QEvent : : LanguageChange
MW->>MW : changeEvent 重译 UI
```

**图表来源**
- [src/core/I18nManager.cpp:22-56](file://src/core/I18nManager.cpp#L22-L56)
- [src/ui/MainWindowRetranslate.cpp:16-210](file://src/ui/MainWindowRetranslate.cpp#L16-L210)

**章节来源**
- [src/core/I18nManager.cpp:22-56](file://src/core/I18nManager.cpp#L22-L56)
- [src/ui/MainWindowRetranslate.cpp:16-210](file://src/ui/MainWindowRetranslate.cpp#L16-L210)

### 系统语言探测
- systemLanguage() 基于 QLocale::system().name() 判断：
  - 若语言名前缀为 "zh"，返回 Chinese。
  - 否则返回 English。
- 可用于启动时初始化默认语言。

**章节来源**
- [src/core/I18nManager.cpp:73-82](file://src/core/I18nManager.cpp#L73-L82)

## 依赖关系分析
- I18nManager 依赖：
  - QApplication：installTranslator/removeTranslator。
  - QTranslator：加载 .qm 资源。
  - QLocale：系统语言探测。
- UI 层依赖：
  - MainWindow 及其子组件：通过 tr(...) 和 changeEvent 重译。
  - 各 Dock/Widget：各自实现 retranslateUI 或 changeEvent。

```mermaid
graph LR
I18n["I18nManager"] --> QTApp["QApplication"]
I18n --> QTrans["QTranslator"]
I18n --> QLoc["QLocale"]
MW["MainWindow"] --> I18n
MW --> TR["tr()/LanguageChange"]
```

**图表来源**
- [src/core/I18nManager.cpp:1-83](file://src/core/I18nManager.cpp#L1-L83)
- [src/ui/MainWindowRetranslate.cpp:1-218](file://src/ui/MainWindowRetranslate.cpp#L1-L218)

**章节来源**
- [src/core/I18nManager.cpp:1-83](file://src/core/I18nManager.cpp#L1-L83)
- [src/ui/MainWindowRetranslate.cpp:1-218](file://src/ui/MainWindowRetranslate.cpp#L1-L218)

## 性能考虑
- 翻译器复用：I18nManager 仅持有一个 QTranslator 实例，切换语言时移除旧翻译器并安装新的，避免频繁创建销毁开销。
- 资源路径：使用资源路径（:/translations/*.qm）减少磁盘 IO，提升加载速度。
- 首次加载优化：当当前语言等于目标语言且非默认中文时直接返回，避免重复加载。
- 批量重译：UI 层集中处理 LanguageChange，减少多次分散刷新带来的抖动。
- 建议：
  - 保持 .ts 与 .qm 同步，避免缺失翻译导致回退到 source 文本。
  - 控制 .qm 体积，按需拆分模块翻译（当前已按 context 分组）。
  - 避免在高频路径中调用 tr(...) 构造复杂对象，尽量在 UI 构建阶段设置文本。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 现象：切换语言后界面未更新
  - 检查 MainWindow::changeEvent 是否被调用（确保 QApplication 安装了翻译器）。
  - 确认 tr(...) 文本是否在 .ts/.qm 中存在对应翻译。
  - 检查是否有自定义 Widget 未实现 retranslateUI 或未响应 LanguageChange。
- 现象：语言切换无效或仍显示英文
  - 确认 I18nManager::loadTranslation 是否正确选择 qm 路径。
  - 验证资源路径 :/translations/ModelViewer_<lang>.qm 是否存在。
  - 检查 setLanguage 是否被正确调用，且非默认中文分支未被提前返回。
- 现象：系统语言检测不准确
  - 检查 QLocale::system().name() 返回值是否符合预期（如 zh-CN、zh-TW 等）。
  - 如需更细粒度匹配，可扩展 systemLanguage 的判断逻辑。

**章节来源**
- [src/core/I18nManager.cpp:22-56](file://src/core/I18nManager.cpp#L22-L56)
- [src/ui/MainWindowRetranslate.cpp:16-210](file://src/ui/MainWindowRetranslate.cpp#L16-L210)

## 结论
I18nManager 以简洁的单例模式封装了 Qt 翻译系统的核心流程，配合 UI 层的 LanguageChange 重译机制，实现了稳定高效的运行时语言切换。翻译资源采用 .ts/.qm 标准流程，结合资源路径与上下文分组，既保证了可维护性，也兼顾了性能。遵循本文的最佳实践，可快速扩展新语言并确保界面一致性。

[本节为总结，不直接分析具体文件]

## 附录：常用操作与最佳实践

- 添加新语言支持
  - 在 translations 下新增 ModelViewer_xx.ts，复制现有 ts 结构并填写 translation。
  - 运行 lupdate 更新源文件，完成后运行 lrelease 生成 .qm。
  - 在 I18nManager::loadTranslation 中添加新语言的 qm 路径映射。
  - 在 Language 枚举中新增语言常量，并在 systemLanguage 中补充探测逻辑（可选）。

- 动态切换界面语言
  - 调用 I18nManager::instance().setLanguage(I18nManager::Chinese/English)。
  - 监听 languageChanged 信号以执行额外逻辑（如保存偏好、刷新特定控件）。

- 获取本地化文本
  - 在 UI 代码中使用 tr("...")，确保 .ts 中包含对应 source。
  - 对于动态拼接文本，使用 arg(...) 占位符，并在 .ts 中保留 %1/%2 等占位。

- 与 Qt Translation 系统集成要点
  - 使用资源路径加载 .qm，避免外部依赖。
  - 仅在必要时安装/移除翻译器，避免频繁切换造成 UI 闪烁。
  - 确保所有可见文本都经过 tr(...) 包裹，以便 LanguageChange 时统一重译。

**章节来源**
- [src/core/I18nManager.cpp:32-56](file://src/core/I18nManager.cpp#L32-L56)
- [src/ui/MainWindowRetranslate.cpp:16-210](file://src/ui/MainWindowRetranslate.cpp#L16-L210)
- [translations/ModelViewer_en.ts:1-800](file://translations/ModelViewer_en.ts#L1-L800)
- [translations/ModelViewer_zh_CN.ts:1-800](file://translations/ModelViewer_zh_CN.ts#L1-L800)