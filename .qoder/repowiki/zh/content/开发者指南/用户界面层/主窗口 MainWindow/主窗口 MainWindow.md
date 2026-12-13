# 主窗口 MainWindow

<cite>
**本文引用的文件**   
- [MainWindow.h](file://src/ui/MainWindow.h)
- [MainWindow.cpp](file://src/ui/MainWindow.cpp)
- [MainWindowFileOps.cpp](file://src/ui/MainWindowFileOps.cpp)
- [MainWindowMenu.cpp](file://src/ui/MainWindowMenu.cpp)
- [MainWindowNav.cpp](file://src/ui/MainWindowNav.cpp)
- [MainWindowRetranslate.cpp](file://src/ui/MainWindowRetranslate.cpp)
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
10. [附录：扩展开发指南与最佳实践](#附录扩展开发指南与最佳实践)

## 简介

本文面向 PicModelViewerTool 的主窗口组件，围绕 `MainWindow` 类展开技术说明。文档重点包括：

- 多页面堆叠布局的实现机制，包括欢迎页、模型页、图片页和矢量页。
- 文件操作功能，包括打开、导入、关闭模型的完整流程，以及异步加载、批量处理和错误处理。
- 菜单栏与工具栏的构建逻辑，包括菜单项动态更新、动作组管理和快捷键绑定。
- 状态栏管理机制，包括 FPS 显示、顶点数统计、坐标显示等实时信息更新。
- 拖放功能的实现，包括文件拖拽识别、路径标准化和多格式支持。
- 窗口事件处理、主题切换、语言切换和全屏模式的技术细节。
- 主窗口扩展开发的指南与最佳实践。

该组件是应用的用户界面中枢，负责装配 UI、协调加载器、管理视图切换、维护状态栏与停靠面板，并对外暴露统一的打开与导入接口。

## 项目结构

主窗口相关代码集中在 `src/ui` 目录中，并按职责拆分为多个源文件：

| 文件 | 主要职责 |
|---|---|
| `MainWindow.h` | 声明主窗口类、页面索引、成员变量、公共接口与受保护方法 |
| `MainWindow.cpp` | 窗口生命周期、UI 装配、主题背景、状态栏、停靠面板、屏幕校正 |
| `MainWindowFileOps.cpp` | 打开、导入、关闭模型、批量加载、拖放、截图、导出、出图 |
| `MainWindowMenu.cpp` | 菜单栏、工具栏、语言与主题菜单、偏好设置入口 |
| `MainWindowNav.cpp` | 信号连接、全屏切换、窗口缩放、目录导航、FPS 与场景联动 |
| `MainWindowRetranslate.cpp` | 语言切换后的界面文本重译 |

```mermaid
graph TB
MainWindow["主窗口 MainWindow"]
Menu["菜单栏与工具栏<br/>MainWindowMenu.cpp"]
FileOps["文件操作与拖放<br/>MainWindowFileOps.cpp"]
Nav["信号连接与导航<br/>MainWindowNav.cpp"]
Retranslate["语言重译<br/>MainWindowRetranslate.cpp"]
Core["核心声明<br/>MainWindow.h"]
Core --> Menu
Core --> FileOps
Core --> Nav
Core --> Retranslate
Menu --> MainWindow
FileOps --> MainWindow
Nav --> MainWindow
Retranslate --> MainWindow
```

**图表来源**
- [MainWindow.h:41-322](file://src/ui/MainWindow.h#L41-L322)
- [MainWindow.cpp:86-212](file://src/ui/MainWindow.cpp#L86-L212)
- [MainWindowMenu.cpp:62-507](file://src/ui/MainWindowMenu.cpp#L62-L507)
- [MainWindowFileOps.cpp:58-233](file://src/ui/MainWindowFileOps.cpp#L58-L233)
- [MainWindowNav.cpp:56-461](file://src/ui/MainWindowNav.cpp#L56-L461)
- [MainWindowRetranslate.cpp:16-210](file://src/ui/MainWindowRetranslate.cpp#L16-L210)

**章节来源**
- [MainWindow.h:41-322](file://src/ui/MainWindow.h#L41-L322)
- [MainWindow.cpp:86-212](file://src/ui/MainWindow.cpp#L86-L212)
- [MainWindowMenu.cpp:62-507](file://src/ui/MainWindowMenu.cpp#L62-L507)
- [MainWindowFileOps.cpp:58-233](file://src/ui/MainWindowFileOps.cpp#L58-L233)
- [MainWindowNav.cpp:56-461](file://src/ui/MainWindowNav.cpp#L56-L461)
- [MainWindowRetranslate.cpp:16-210](file://src/ui/MainWindowRetranslate.cpp#L16-L210)

## 核心组件

`MainWindow` 继承自 `QMainWindow`，是应用的中央控制类。它通过以下核心能力组织整个界面：

- **页面索引**：使用 `PageIndex` 枚举统一表示欢迎页、模型页、图片页和矢量页，避免魔法数字。
- **堆叠控件**：使用 `QStackedWidget` 承载欢迎页、OSG 三维视图、图片查看器和矢量查看器。
- **异步加载器**：通过 `AsyncModelLoader` 和 `AsyncGdalLoader` 在后台线程加载模型、栅格和矢量数据。
- **加载批次协调**：使用 `LoadCoordinator` 记录总数、已加载数、失败数、主文件和跳过数。
- **状态快照**：使用 `StatsSnapshot` 缓存当前页面的统计语义，便于语言切换后重新生成标签文本。
- **主题控制器**：委托 `ThemeController` 管理样式表、图标着色和应用图标。
- **最近文件服务**：通过 `RecentFiles` 管理最近文件菜单、持久化和欢迎页展示。
- **渲染选项绑定**：通过 `RenderOptionsBinder` 创建渲染开关菜单并与 OSG 控件双向同步。

```mermaid
classDiagram
class MainWindow {
+loadModel(filePath)
+openFiles(filePaths)
+importFiles(filePaths)
+showPage(page)
+setTheme(theme)
+toggleFullScreen()
-setupUI()
-setupMenuBar()
-setupToolBar()
-setupStatusBar()
-setupDockWidgets()
-setupConnections()
-loadFiles(filePaths, append)
-loadModelBatch(paths, append)
-loadVectorBatch(paths, append)
-applyModelResult(result)
-onRasterReady(result)
-onVectorReady(result)
-finishModelBatch()
-finishVectorBatch()
-updateStatsLabels()
-screenClampToAvailable()
}
class ThemeController {
+setTheme(theme)
+reapplyWindowChrome()
}
class RecentFiles {
+files()
+add(path)
+clear()
+save()
+rebuildMenu()
}
class RenderOptionsBinder {
+retranslate()
}
class LoadCoordinator {
+begin(options)
+recordModelResult(result)
+recordRasterResult(ok, path, error)
+recordVectorResult(ok, path, error)
+allResultsArrived()
+markFinished()
+options()
+primaryPath()
+vertexCount()
+faceCount()
+skipped()
}
MainWindow --> ThemeController : "使用"
MainWindow --> RecentFiles : "使用"
MainWindow --> RenderOptionsBinder : "使用"
MainWindow --> LoadCoordinator : "使用"
```

**图表来源**
- [MainWindow.h:41-322](file://src/ui/MainWindow.h#L41-L322)
- [MainWindow.cpp:86-212](file://src/ui/MainWindow.cpp#L86-L212)
- [MainWindowFileOps.cpp:129-233](file://src/ui/MainWindowFileOps.cpp#L129-L233)

**章节来源**
- [MainWindow.h:41-322](file://src/ui/MainWindow.h#L41-L322)
- [MainWindow.cpp:86-212](file://src/ui/MainWindow.cpp#L86-L212)

## 架构总览

主窗口采用分层协作架构：

- **界面层**：菜单栏、工具栏、状态栏、停靠面板和堆叠页面。
- **控制层**：`MainWindow` 负责动作分发、页面切换、状态同步和窗口事件。
- **加载层**：`AsyncModelLoader` 和 `AsyncGdalLoader` 负责后台加载。
- **视图层**：`OSGWidget`、`ImageViewerWidget`、`VectorViewerWidget` 和 `WelcomeWidget` 分别负责三维模型、图片、矢量和欢迎页展示。
- **服务层**：`ThemeController`、`RecentFiles`、`SettingsService`、`FormatRegistry`、`I18nManager` 提供主题、最近文件、设置、格式注册和国际化工具。

```mermaid
graph TB
subgraph "界面层"
MenuBar["菜单栏"]
ToolBar["工具栏"]
StatusBar["状态栏"]
DockWidgets["停靠面板"]
StackPages["堆叠页面"]
end
subgraph "控制层"
MainWindowCtrl["MainWindow"]
end
subgraph "加载层"
AsyncModelLoader["AsyncModelLoader"]
AsyncGdalLoader["AsyncGdalLoader"]
end
subgraph "视图层"
OSGWidget["OSGWidget"]
ImageViewer["ImageViewerWidget"]
VectorViewer["VectorViewerWidget"]
WelcomeWidget["WelcomeWidget"]
end
subgraph "服务层"
ThemeController["ThemeController"]
RecentFiles["RecentFiles"]
SettingsService["SettingsService"]
FormatRegistry["FormatRegistry"]
I18nManager["I18nManager"]
end
MainWindowCtrl --> MenuBar
MainWindowCtrl --> ToolBar
MainWindowCtrl --> StatusBar
MainWindowCtrl --> DockWidgets
MainWindowCtrl --> StackPages
MainWindowCtrl --> AsyncModelLoader
MainWindowCtrl --> AsyncGdalLoader
MainWindowCtrl --> ThemeController
MainWindowCtrl --> RecentFiles
MainWindowCtrl --> SettingsService
MainWindowCtrl --> FormatRegistry
MainWindowCtrl --> I18nManager
StackPages --> OSGWidget
StackPages --> ImageViewer
StackPages --> VectorViewer
StackPages --> WelcomeWidget
```

**图表来源**
- [MainWindow.h:41-322](file://src/ui/MainWindow.h#L41-L322)
- [MainWindow.cpp:128-212](file://src/ui/MainWindow.cpp#L128-L212)
- [MainWindowMenu.cpp:62-507](file://src/ui/MainWindowMenu.cpp#L62-L507)
- [MainWindowFileOps.cpp:129-233](file://src/ui/MainWindowFileOps.cpp#L129-L233)
- [MainWindowNav.cpp:56-461](file://src/ui/MainWindowNav.cpp#L56-L461)

## 详细组件分析

### 多页面堆叠布局

主窗口使用 `QStackedWidget` 管理四个页面：

| 页面 | 索引 | 内容 |
|---|---|---|
| 欢迎页 | `PageWelcome` | 欢迎界面、最近文件、打开入口 |
| 模型页 | `PageModel` | OSG 三维视图、场景树、节点编辑器、模型信息 |
| 图片页 | `PageImage` | 图片查看器，用于位图和栅格 |
| 矢量页 | `PageVector` | 矢量查看器，用于矢量要素 |

页面切换由 `showPage` 完成，它会设置堆叠索引并清理其他视图的残留内容。切换到模型页时，还会主动把焦点交给 OSG 控件，使键盘操作立即可用。

```mermaid
flowchart TD
Start(["进入 showPage"]) --> SetIndex["设置堆叠索引"]
SetIndex --> ClearOther["清理其他视图残留"]
ClearOther --> IsModel{"是否模型页"}
IsModel --> |是| FocusOSG["把焦点交给 OSG 控件"]
IsModel --> |否| End(["结束"])
FocusOSG --> End
```

**图表来源**
- [MainWindow.cpp:479-488](file://src/ui/MainWindow.cpp#L479-L488)
- [MainWindow.cpp:490-510](file://src/ui/MainWindow.cpp#L490-L510)

**章节来源**
- [MainWindow.h:49-56](file://src/ui/MainWindow.h#L49-L56)
- [MainWindow.cpp:165-188](file://src/ui/MainWindow.cpp#L165-L188)
- [MainWindow.cpp:479-510](file://src/ui/MainWindow.cpp#L479-L510)

### 文件操作：打开、导入与关闭

文件操作分为三类：

- **打开**：清空当前视图后再加载，可多选；模型和矢量可多个，图片和栅格只取第一张。
- **导入**：追加到当前视图，不支持图片；根据当前页面决定追加到模型还是矢量。
- **关闭**：清空撤销栈、重置加载批次、清理所有视图、回到欢迎页。

打开和导入最终都进入 `loadFiles`，按类别分组后交给对应批次处理。模型批次走 `AsyncModelLoader`，矢量批次走 `AsyncGdalLoader`，栅格也走 GDAL 后台线程，图片则直接加载。

```mermaid
sequenceDiagram
participant User as "用户"
participant MainWindow as "MainWindow"
participant FormatRegistry as "FormatRegistry"
participant Loader as "AsyncModelLoader / AsyncGdalLoader"
participant View as "视图控件"
User->>MainWindow : 调用 openFiles 或 importFiles
MainWindow->>MainWindow : normalizeFiles 去重并转绝对路径
MainWindow->>FormatRegistry : categoryOf 分类
FormatRegistry-->>MainWindow : 模型 / 矢量 / 图片 / 栅格
MainWindow->>MainWindow : loadFiles 分组并记录批次
alt 模型
MainWindow->>Loader : requestLoad
Loader-->>MainWindow : loadResultReady
MainWindow->>View : setSceneData 或 appendSceneData
else 矢量
MainWindow->>Loader : requestVector
Loader-->>MainWindow : vectorReady
MainWindow->>View : loadData
else 栅格
MainWindow->>Loader : requestRaster
Loader-->>MainWindow : rasterReady
MainWindow->>View : loadImage
else 图片
MainWindow->>View : loadImage
end
MainWindow->>MainWindow : finishModelBatch 或 finishVectorBatch
MainWindow->>MainWindow : updateStatsLabels 与更新状态栏
```

**图表来源**
- [MainWindowFileOps.cpp:58-127](file://src/ui/MainWindowFileOps.cpp#L58-L127)
- [MainWindowFileOps.cpp:129-233](file://src/ui/MainWindowFileOps.cpp#L129-L233)
- [MainWindowFileOps.cpp:235-349](file://src/ui/MainWindowFileOps.cpp#L235-L349)
- [MainWindowFileOps.cpp:418-470](file://src/ui/MainWindowFileOps.cpp#L418-L470)
- [MainWindowFileOps.cpp:472-616](file://src/ui/MainWindowFileOps.cpp#L472-L616)

**章节来源**
- [MainWindowFileOps.cpp:58-127](file://src/ui/MainWindowFileOps.cpp#L58-L127)
- [MainWindowFileOps.cpp:129-233](file://src/ui/MainWindowFileOps.cpp#L129-L233)
- [MainWindowFileOps.cpp:235-349](file://src/ui/MainWindowFileOps.cpp#L235-L349)
- [MainWindowFileOps.cpp:418-470](file://src/ui/MainWindowFileOps.cpp#L418-L470)
- [MainWindowFileOps.cpp:472-616](file://src/ui/MainWindowFileOps.cpp#L472-L616)

### 异步加载与批量处理

异步加载的核心目标是避免界面卡顿：

- 模型加载由 `AsyncModelLoader` 串行排队，结果通过 `loadResultReady` 回到主线程。
- 栅格和矢量加载由 `AsyncGdalLoader` 在后台线程读取，结果通过 `rasterReady` 和 `vectorReady` 回到主线程。
- 批量加载使用 `LoadCoordinator` 记录总数、已加载数、失败数和主文件路径。
- 矢量批量加载会合并多个文件的要素，并在最后一个结果到达后才刷新界面。
- 模型批量加载会在全部结果写入场景后统一取景，避免每次追加都重置相机。

```mermaid
flowchart TD
Start(["开始批量加载"]) --> Normalize["normalizeFiles 去重与绝对路径"]
Normalize --> Group["按类别分组"]
Group --> Models{"有模型"}
Models --> |是| ModelBatch["loadModelBatch"]
Models --> |否| Vectors{"有矢量"}
Vectors --> |是| VectorBatch["loadVectorBatch"]
Vectors --> |否| RasterOrImage{"栅格或图片"}
RasterOrImage --> |栅格| RasterLoad["requestRasterLoad"]
RasterOrImage --> |图片| ImageLoad["doLoadImage"]
ModelBatch --> ModelResult["onModelLoadFinished"]
VectorBatch --> VectorResult["onVectorReady"]
RasterLoad --> RasterResult["onRasterReady"]
ImageLoad --> Finish["finishLoad"]
ModelResult --> Finish
VectorResult --> Finish
RasterResult --> Finish
```

**图表来源**
- [MainWindowFileOps.cpp:129-233](file://src/ui/MainWindowFileOps.cpp#L129-L233)
- [MainWindowFileOps.cpp:235-349](file://src/ui/MainWindowFileOps.cpp#L235-L349)
- [MainWindowFileOps.cpp:418-470](file://src/ui/MainWindowFileOps.cpp#L418-L470)
- [MainWindowFileOps.cpp:472-616](file://src/ui/MainWindowFileOps.cpp#L472-L616)

**章节来源**
- [MainWindowFileOps.cpp:129-233](file://src/ui/MainWindowFileOps.cpp#L129-L233)
- [MainWindowFileOps.cpp:235-349](file://src/ui/MainWindowFileOps.cpp#L235-L349)
- [MainWindowFileOps.cpp:418-470](file://src/ui/MainWindowFileOps.cpp#L418-L470)
- [MainWindowFileOps.cpp:472-616](file://src/ui/MainWindowFileOps.cpp#L472-L616)

### 错误处理机制

错误处理贯穿文件操作全流程：

- 打开或导入过程中若没有成功加载任何文件，状态栏会显示红色加粗错误消息，并在非静默模式下弹出警告对话框。
- 栅格和矢量加载失败时，会记录错误信息并通过 `firstError` 返回给状态栏。
- 矢量批量加载会区分有效结果和失败结果，失败结果计入失败数，但不中断其余文件加载。
- 图片加载失败时会回退到 QImage 读取，仍失败则提示具体文件名。
- 批量加载结束后，跳过文件数会通过 `appendSkippedNotice` 附加到状态栏末尾。

```mermaid
flowchart TD
Start(["加载请求"]) --> Load["执行加载"]
Load --> Valid{"结果有效"}
Valid --> |是| Record["记录成功结果"]
Valid --> |否| Error["记录错误信息"]
Record --> AllDone{"所有结果到达"}
Error --> AllDone
AllDone --> |是| Finish["统一收尾"]
AllDone --> |否| Wait["等待更多结果"]
Finish --> Status{"是否有错误"}
Status --> |是| ShowError["状态栏显示错误"]
Status --> |否| Success["显示加载成功"]
ShowError --> Notice["附加跳过提示"]
Success --> Notice
```

**图表来源**
- [MainWindowFileOps.cpp:284-349](file://src/ui/MainWindowFileOps.cpp#L284-L349)
- [MainWindowFileOps.cpp:424-447](file://src/ui/MainWindowFileOps.cpp#L424-L447)
- [MainWindowFileOps.cpp:494-616](file://src/ui/MainWindowFileOps.cpp#L494-L616)
- [MainWindowFileOps.cpp:356-364](file://src/ui/MainWindowFileOps.cpp#L356-L364)

**章节来源**
- [MainWindowFileOps.cpp:284-349](file://src/ui/MainWindowFileOps.cpp#L284-L349)
- [MainWindowFileOps.cpp:424-447](file://src/ui/MainWindowFileOps.cpp#L424-L447)
- [MainWindowFileOps.cpp:494-616](file://src/ui/MainWindowFileOps.cpp#L494-L616)
- [MainWindowFileOps.cpp:356-364](file://src/ui/MainWindowFileOps.cpp#L356-L364)

### 菜单栏与工具栏构建

菜单栏和工具栏由 `setupMenuBar` 和 `setupToolBar` 构建，包含以下关键设计：

- **文件菜单**：打开、导入、最近文件、上一个文件、下一个文件、关闭、导出场景、退出。
- **编辑菜单**：撤销、重做、删除节点、隐藏显示节点、复制节点。
- **视图菜单**：重置视图、适配视图、标准视图、正交投影、显示模式、相机操纵器、渲染开关、剖切面、面板、全屏。
- **工具菜单**：截图、出图、测量、批量转换、偏好设置、OSG 处理器。
- **帮助菜单**：语言、主题、关于。
- **工具栏**：按任务分组，使用短标题，下拉按钮复用同一批 QAction，保证勾选状态一致。
- **动作组**：标准视图、显示模式、相机操纵器、测量、语言、主题均使用 `QActionGroup` 管理互斥状态。
- **快捷键**：部分快捷键由 Qt 提供，相机操纵器快捷键通过 `Qt::WidgetShortcut` 只在 3D 视图获得焦点时生效。

```mermaid
graph TB
Menu["菜单栏"]
File["文件菜单"]
Edit["编辑菜单"]
View["视图菜单"]
Tools["工具菜单"]
Help["帮助菜单"]
Toolbar["工具栏"]
Menu --> File
Menu --> Edit
Menu --> View
Menu --> Tools
Menu --> Help
Toolbar --> File
Toolbar --> Edit
Toolbar --> View
Toolbar --> Tools
```

**图表来源**
- [MainWindowMenu.cpp:62-507](file://src/ui/MainWindowMenu.cpp#L62-L507)
- [MainWindowMenu.cpp:509-580](file://src/ui/MainWindowMenu.cpp#L509-L580)
- [MainWindowMenu.cpp:582-622](file://src/ui/MainWindowMenu.cpp#L582-L622)

**章节来源**
- [MainWindowMenu.cpp:62-507](file://src/ui/MainWindowMenu.cpp#L62-L507)
- [MainWindowMenu.cpp:509-580](file://src/ui/MainWindowMenu.cpp#L509-L580)
- [MainWindowMenu.cpp:582-622](file://src/ui/MainWindowMenu.cpp#L582-L622)

### 状态栏管理

状态栏包含以下实时信息：

| 标签 | 用途 | 更新来源 |
|---|---|---|
| 状态标签 | 显示就绪、加载中、加载成功或错误 | 文件操作、加载回调 |
| 文件索引标签 | 显示当前文件序号与总数 | 目录扫描与导航 |
| 顶点标签 | 显示顶点数、图像尺寸、栅格尺寸或要素数 | 加载结果与统计快照 |
| 面数标签 | 显示面数、数据类型或几何类型 | 加载结果与统计快照 |
| 坐标标签 | 显示鼠标在世界坐标系下的位置 | OSG 光标命中信号 |
| FPS 标签 | 显示渲染帧率 | OSG FPS 信号 |

统计标签使用 `StatsSnapshot` 缓存数值，语言切换时无法从控件反推语义，因此需要重新生成文本。

```mermaid
flowchart TD
Start(["状态栏初始化"]) --> Labels["创建各标签与分隔线"]
Labels --> AddStatus["添加状态标签"]
AddStatus --> AddIndex["添加文件索引标签"]
AddIndex --> AddVertex["添加顶点标签"]
AddVertex --> AddFace["添加面数标签"]
AddFace --> AddCoord["添加坐标标签"]
AddCoord --> AddFPS["添加 FPS 标签"]
AddFPS --> Update["按需更新统计标签"]
```

**图表来源**
- [MainWindow.cpp:236-277](file://src/ui/MainWindow.cpp#L236-L277)
- [MainWindow.cpp:279-311](file://src/ui/MainWindow.cpp#L279-L311)
- [MainWindowNav.cpp:260-263](file://src/ui/MainWindowNav.cpp#L260-L263)
- [MainWindowNav.cpp:81-91](file://src/ui/MainWindowNav.cpp#L81-L91)

**章节来源**
- [MainWindow.cpp:236-311](file://src/ui/MainWindow.cpp#L236-L311)
- [MainWindowNav.cpp:81-91](file://src/ui/MainWindowNav.cpp#L81-L91)
- [MainWindowNav.cpp:260-263](file://src/ui/MainWindowNav.cpp#L260-L263)

### 拖放功能实现

拖放功能分为两个层次：

- **主窗口拖放**：`dragEnterEvent` 检查 MIME 数据中的本地文件，`dropEvent` 收集受支持的文件并调用 `openFiles`。
- **欢迎页拖放**：欢迎页内部实现第一个受支持本地文件的识别，松手后触发 `fileDropped`，最终进入 `loadModel`。

路径标准化由 `normalizeFiles` 完成，它会去重并转换为绝对路径，不过滤扩展名，因为“所有文件”过滤器选择后会尝试当模型打开。

```mermaid
flowchart TD
Enter(["拖入事件"]) --> CheckMime{"MIME 数据含 URL"}
CheckMime --> |否| Ignore["忽略本次拖放"]
CheckMime --> |是| Collect["收集本地文件"]
Collect --> Filter["过滤非文件或不受支持格式"]
Filter --> Empty{"结果为空"}
Empty --> |是| Ignore
Empty --> |否| Accept["接受提议动作"]
Accept --> Drop["松开事件"]
Drop --> Open["openFiles 打开"]
```

**图表来源**
- [MainWindowFileOps.cpp:785-827](file://src/ui/MainWindowFileOps.cpp#L785-L827)
- [MainWindowFileOps.cpp:366-379](file://src/ui/MainWindowFileOps.cpp#L366-L379)

**章节来源**
- [MainWindowFileOps.cpp:785-827](file://src/ui/MainWindowFileOps.cpp#L785-L827)
- [MainWindowFileOps.cpp:366-379](file://src/ui/MainWindowFileOps.cpp#L366-L379)

### 窗口事件处理、主题切换、语言切换与全屏模式

- **窗口事件**：`showEvent` 在窗口真正显示后重新应用原生标题栏属性，并首次显示后校正窗口位置，防止状态栏被挤出屏幕。
- **主题切换**：`setTheme` 委托 `ThemeController` 应用样式表、图标着色和应用图标，同时更新 3D 视口背景色和主题动作勾选状态。
- **语言切换**：语言切换通过 `I18nManager` 触发 `LanguageChange` 事件，`changeEvent` 重译菜单、工具栏、状态栏、停靠面板和欢迎页。
- **全屏模式**：`toggleFullScreen` 切换全屏状态并同步动作勾选；`scaleWindowSize` 以窗口中心为基准按 10% 步长缩放窗口。

```mermaid
stateDiagram-v2
[*] --> 正常
正常 --> 全屏 : "切换全屏"
全屏 --> 正常 : "切换全屏"
正常 --> 主题切换 : "选择主题"
主题切换 --> 正常 : "应用主题"
正常 --> 语言切换 : "选择语言"
语言切换 --> 正常 : "重译界面"
```

**图表来源**
- [MainWindow.cpp:512-562](file://src/ui/MainWindow.cpp#L512-L562)
- [MainWindowNav.cpp:463-500](file://src/ui/MainWindowNav.cpp#L463-L500)
- [MainWindowRetranslate.cpp:16-210](file://src/ui/MainWindowRetranslate.cpp#L16-L210)

**章节来源**
- [MainWindow.cpp:512-562](file://src/ui/MainWindow.cpp#L512-L562)
- [MainWindowNav.cpp:463-500](file://src/ui/MainWindowNav.cpp#L463-L500)
- [MainWindowRetranslate.cpp:16-210](file://src/ui/MainWindowRetranslate.cpp#L16-L210)

## 依赖关系分析

主窗口的依赖关系呈现清晰的分层结构：

- **UI 依赖**：依赖 `QMainWindow`、`QStackedWidget`、`QMenu`、`QAction`、`QDockWidget`、`QUndoStack`。
- **渲染依赖**：依赖 `OSGWidget`、`osg::Node`、`osg::Image`。
- **加载依赖**：依赖 `AsyncModelLoader`、`AsyncGdalLoader`、`ModelLoader`、`GdalRasterLoader`、`GdalVectorLoader`。
- **服务依赖**：依赖 `ThemeController`、`RecentFiles`、`SettingsService`、`FormatRegistry`、`I18nManager`、`Logger`、`PathUtils`。
- **UI 组件依赖**：依赖 `WelcomeWidget`、`ModelInfoDock`、`SceneTreeDock`、`NodeEditorDock`、`PreProcessDock`、`PostProcessDock`、`SectionDock`、`ImageViewerWidget`、`VectorViewerWidget`。

```mermaid
graph TB
MainWindow["MainWindow"]
OSG["OSGWidget"]
AsyncModel["AsyncModelLoader"]
AsyncGdal["AsyncGdalLoader"]
Theme["ThemeController"]
Recent["RecentFiles"]
Settings["SettingsService"]
Format["FormatRegistry"]
I18n["I18nManager"]
Docks["停靠面板集合"]
Viewers["视图控件集合"]
MainWindow --> OSG
MainWindow --> AsyncModel
MainWindow --> AsyncGdal
MainWindow --> Theme
MainWindow --> Recent
MainWindow --> Settings
MainWindow --> Format
MainWindow --> I18n
MainWindow --> Docks
MainWindow --> Viewers
```

**图表来源**
- [MainWindow.h:15-39](file://src/ui/MainWindow.h#L15-L39)
- [MainWindow.h:152-322](file://src/ui/MainWindow.h#L152-L322)

**章节来源**
- [MainWindow.h:15-39](file://src/ui/MainWindow.h#L15-L39)
- [MainWindow.h:152-322](file://src/ui/MainWindow.h#L152-L322)

## 性能考虑

主窗口在性能方面做了以下优化：

- **异步加载**：模型、栅格和矢量加载都在后台线程进行，避免阻塞界面线程。
- **按需渲染**：静态场景默认停帧，可在偏好设置中关闭以回到常驻满帧。
- **批量取景**：模型批量加载完成后统一取景，避免每次追加都重置相机。
- **撤销上限**：撤销栈上限由用户设置控制，避免历史快照线性增长内存。
- **窗口尺寸限制**：最小尺寸为 880x560，避免过小导致内容不可读。
- **屏幕校正**：窗口首次显示后校正位置，防止状态栏被挤出屏幕。

[本节为通用性能指导，不直接分析具体文件，因此不附加章节来源]

## 故障排查指南

常见问题及排查方向：

| 问题 | 可能原因 | 排查方向 |
|---|---|---|
| 拖放无响应 | MIME 数据不含本地文件或格式不受支持 | 检查 `droppedFiles` 过滤逻辑 |
| 加载失败但无提示 | 静默加载或未记录错误 | 检查 `m_silentLoad` 与 `LoadCoordinator` 错误记录 |
| 状态栏统计未更新 | 统计快照未写入或语言切换未重建 | 检查 `updateStatsLabels` 与 `StatsSnapshot` |
| 主题切换后 3D 背景不一致 | 未更新 OSG 背景色 | 检查 `setTheme` 中的背景色设置 |
| 语言切换后菜单未重译 | 未触发 `LanguageChange` 或遗漏重译项 | 检查 `changeEvent` 与 `retranslateUI` |
| 全屏后窗口位置异常 | 未校正屏幕可用区域 | 检查 `screenClampToAvailable` 与 `showEvent` |

**章节来源**
- [MainWindowFileOps.cpp:785-827](file://src/ui/MainWindowFileOps.cpp#L785-L827)
- [MainWindowFileOps.cpp:284-349](file://src/ui/MainWindowFileOps.cpp#L284-L349)
- [MainWindow.cpp:279-311](file://src/ui/MainWindow.cpp#L279-L311)
- [MainWindow.cpp:512-562](file://src/ui/MainWindow.cpp#L512-L562)
- [MainWindowRetranslate.cpp:16-210](file://src/ui/MainWindowRetranslate.cpp#L16-L210)

## 结论

`MainWindow` 是 PicModelViewerTool 的主窗口中枢，承担了界面装配、文件操作、异步加载、状态管理、主题与语言切换、全屏与窗口缩放等核心职责。其设计通过页面索引、加载批次、统计快照和服务对象实现了清晰的职责分离，既保证了用户体验，也为后续扩展提供了稳定基础。

[本节为总结性内容，不直接分析具体文件，因此不附加章节来源]

## 附录：扩展开发指南与最佳实践

### 新增页面

- 在 `PageIndex` 枚举中新增页面索引。
- 在 `setupUI` 中创建新页面控件并加入 `QStackedWidget`。
- 在 `showPage` 中处理新页面的焦点与清理逻辑。
- 在 `clearOtherViewers` 中增加其他页面的清理分支。

### 新增文件格式

- 在 `FormatRegistry` 中注册扩展名与分类。
- 在 `loadFiles` 的分类分支中处理新格式。
- 如需后台加载，接入 `AsyncGdalLoader` 或新建异步加载器。
- 在 `updateStatsLabels` 中补充统计标签语义。

### 新增菜单项

- 在 `setupMenuBar` 中创建 `QAction` 并加入对应菜单。
- 如需互斥状态，加入现有 `QActionGroup`。
- 在 `setupConnections` 中连接触发信号。
- 如需工具栏按钮，在 `setupToolBar` 中添加，并确保 `updateToolBarTexts` 更新短标题。

### 新增状态栏信息

- 在 `setupStatusBar` 中创建标签并加入状态栏。
- 在相应信号回调中更新标签文本。
- 如涉及国际化，在 `changeEvent` 中重译初始文本。

### 最佳实践

- 使用 `LoadCoordinator` 管理批量加载状态，避免散落的状态变量。
- 使用 `StatsSnapshot` 缓存统计语义，确保语言切换后仍可重建标签。
- 使用 `ThemeController` 统一管理主题，避免在主窗口重复实现样式逻辑。
- 使用 `QActionGroup` 管理互斥动作，避免手动维护勾选状态。
- 使用 `QSignalBlocker` 避免信号循环触发导致的勾选状态错乱。
- 使用 `SettingsService` 持久化窗口几何、Dock 布局和偏好设置。
- 使用 `FormatRegistry` 统一判断格式支持，避免硬编码扩展名。

[本节为通用扩展指导，不直接分析具体文件，因此不附加章节来源]