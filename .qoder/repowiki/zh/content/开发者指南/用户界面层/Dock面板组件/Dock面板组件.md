# Dock面板组件

<cite>
**本文引用的文件**   
- [ModelInfoDock.h](file://src/ui/ModelInfoDock.h)
- [ModelInfoDock.cpp](file://src/ui/ModelInfoDock.cpp)
- [SceneTreeDock.h](file://src/ui/SceneTreeDock.h)
- [SceneTreeDock.cpp](file://src/ui/SceneTreeDock.cpp)
- [PreProcessDock.h](file://src/ui/PreProcessDock.h)
- [PreProcessDock.cpp](file://src/ui/PreProcessDock.cpp)
- [PostProcessDock.h](file://src/ui/PostProcessDock.h)
- [PostProcessDock.cpp](file://src/ui/PostProcessDock.cpp)
- [SectionDock.h](file://src/ui/SectionDock.h)
- [SectionDock.cpp](file://src/ui/SectionDock.cpp)
- [MainWindow.h](file://src/ui/MainWindow.h)
- [MainWindow.cpp](file://src/ui/MainWindow.cpp)
</cite>

## 目录

1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与刷新策略](#性能与刷新策略)
8. [故障排查](#故障排查)
9. [结论](#结论)
10. [附录：自定义Dock开发指南](#附录自定义dock开发指南)

## 简介

本文面向 PicModelViewerTool 的 Dock 面板组件，目标是说明以下五个面板的职责、生命周期、布局管理、数据通信、动态更新机制以及扩展规范：

- **ModelInfoDock**：模型、图像、栅格、矢量数据的属性信息展示。
- **SceneTreeDock**：OSG 场景树浏览、节点选择与展开状态保持。
- **PreProcessDock**：前处理渲染特效开关与参数控制。
- **PostProcessDock**：后处理滤镜开关与参数控制。
- **SectionDock**：剖切面启用、轴向、位置与翻转控制。

这些面板统一由 `MainWindow` 创建、停靠、标签化、最小宽度约束和布局恢复；它们通过信号槽、管理器对象或 `OSGWidget` 接口与渲染层交互，并在语言切换时重建界面文本。

## 项目结构

Dock 相关代码集中在 `src/ui` 目录中，每个面板拥有独立的头文件和实现文件，并由主窗口集中装配。

```mermaid
graph TB
MainWindow["MainWindow<br/>主窗口"] --> ModelInfoDock["ModelInfoDock<br/>模型信息"]
MainWindow --> SceneTreeDock["SceneTreeDock<br/>场景树"]
MainWindow --> PreProcessDock["PreProcessDock<br/>前处理"]
MainWindow --> PostProcessDock["PostProcessDock<br/>后处理"]
MainWindow --> SectionDock["SectionDock<br/>剖切面"]
SceneTreeDock --> OSGNode["OSG Node<br/>场景节点"]
ModelInfoDock --> OSGNode
PreProcessDock --> PreManager["PreProcessManager<br/>前处理管理器"]
PostProcessDock --> PostManager["PostProcessManager<br/>后处理管理器"]
SectionDock --> OSGWidget["OSGWidget<br/>渲染控件"]
PreProcessDock --> OSGWidget
PostProcessDock --> OSGWidget
```

**图表来源**
- [MainWindow.cpp:313-450](file://src/ui/MainWindow.cpp#L313-L450)
- [ModelInfoDock.h:20-78](file://src/ui/ModelInfoDock.h#L20-L78)
- [SceneTreeDock.h:11-52](file://src/ui/SceneTreeDock.h#L11-L52)
- [PreProcessDock.h:13-46](file://src/ui/PreProcessDock.h#L13-L46)
- [PostProcessDock.h:15-47](file://src/ui/PostProcessDock.h#L15-L47)
- [SectionDock.h:12-36](file://src/ui/SectionDock.h#L12-L36)

**本节来源**
- [MainWindow.cpp:313-450](file://src/ui/MainWindow.cpp#L313-L450)
- [ModelInfoDock.h:20-78](file://src/ui/ModelInfoDock.h#L20-L78)
- [SceneTreeDock.h:11-52](file://src/ui/SceneTreeDock.h#L11-L52)
- [PreProcessDock.h:13-46](file://src/ui/PreProcessDock.h#L13-L46)
- [PostProcessDock.h:15-47](file://src/ui/PostProcessDock.h#L15-L47)
- [SectionDock.h:12-36](file://src/ui/SectionDock.h#L12-L36)

## 核心组件

### ModelInfoDock：模型信息显示

`ModelInfoDock` 继承自 `QDockWidget`，默认内容为空，根据当前加载的资源类型显示不同信息：

| 资源类型 | 主要接口 | 展示内容 |
|---|---|---|
| 3D 模型 | `updateInfo` | 文件名、路径、大小、格式、加载器、顶点数、面数、网格数、材质数、纹理数、包围盒 |
| 3D 节点 | `updateNodeInfo` | 选中节点名称、类型、子节点数、节点掩码、可绘制对象、顶点、面、包围盒 |
| 图像 | `showImageInfo` | 文件名、路径、大小、格式、图像宽高、像素格式、像素位数、图像大小 |
| 栅格 | `showRasterInfo` | 文件信息、GDAL 元数据、显示图像信息 |
| 矢量 | `showVectorInfo` | 文件信息、几何类型、图层数、要素数、显示数量、CRS、范围 |
| 矢量要素 | `showVectorFeatureInfo` | FID、图层、几何类型、坐标或环点、属性键值 |

该面板使用 `QTreeWidget` 以“分组 + 键值”形式展示信息，并通过 `m_rebuild` 函数指针保存最近一次填充方式，以便在语言切换时重建整棵树。

**本节来源**
- [ModelInfoDock.h:20-78](file://src/ui/ModelInfoDock.h#L20-L78)
- [ModelInfoDock.cpp:14-127](file://src/ui/ModelInfoDock.cpp#L14-L127)
- [ModelInfoDock.cpp:131-164](file://src/ui/ModelInfoDock.cpp#L131-L164)
- [ModelInfoDock.cpp:166-209](file://src/ui/ModelInfoDock.cpp#L166-L209)
- [ModelInfoDock.cpp:213-277](file://src/ui/ModelInfoDock.cpp#L213-L277)
- [ModelInfoDock.cpp:281-370](file://src/ui/ModelInfoDock.cpp#L281-L370)

### SceneTreeDock：场景树浏览

`SceneTreeDock` 使用 `QTreeView` 配合 `QStandardItemModel` 展示 OSG 场景树。它提供：

- `updateTree`：重建场景树，保留用户展开状态与当前选中节点。
- `clearTree`：清空场景树并重置初始展开标记。
- `selectNode`：按节点指针查找并选中对应行。
- `nodeSelected`：当用户点击或键盘导航改变当前项时发出信号。

场景树构建时会跳过高亮覆盖节点，把节点指针以 `quintptr` 存入 `Qt::UserRole`，从而支持展开状态持久化和跨重建的选择恢复。

**本节来源**
- [SceneTreeDock.h:11-52](file://src/ui/SceneTreeDock.h#L11-L52)
- [SceneTreeDock.cpp:20-59](file://src/ui/SceneTreeDock.cpp#L20-L59)
- [SceneTreeDock.cpp:84-142](file://src/ui/SceneTreeDock.cpp#L84-L142)
- [SceneTreeDock.cpp:205-249](file://src/ui/SceneTreeDock.cpp#L205-L249)
- [SceneTreeDock.cpp:251-299](file://src/ui/SceneTreeDock.cpp#L251-L299)

### PreProcessDock：前处理设置

`PreProcessDock` 负责前处理渲染特效的控制。每个特效一行，包含：

- 启用复选框。
- 一个或两个数值滑杆。
- 可选颜色按钮。

面板通过 `PreProcessManager` 读写特效开关、参数和颜色，并通过 `OSGWidget` 触发渲染更新。首次构建时把默认参数写入管理器，语言切换重建后可从管理器读回当前值。

**本节来源**
- [PreProcessDock.h:13-46](file://src/ui/PreProcessDock.h#L13-L46)
- [PreProcessDock.cpp:18-56](file://src/ui/PreProcessDock.cpp#L18-L56)
- [PreProcessDock.cpp:72-238](file://src/ui/PreProcessDock.cpp#L72-L238)
- [PreProcessDock.cpp:240-387](file://src/ui/PreProcessDock.cpp#L240-L387)

### PostProcessDock：后处理效果

`PostProcessDock` 负责后处理滤镜控制，结构与前处理面板类似，但直接操作 `PostProcessManager`。特效分为风格化、色彩、镜头胶片、视觉等分组，每个特效支持启用开关和一至两个参数。

**本节来源**
- [PostProcessDock.h:15-47](file://src/ui/PostProcessDock.h#L15-L47)
- [PostProcessDock.cpp:15-35](file://src/ui/PostProcessDock.cpp#L15-L35)
- [PostProcessDock.cpp:37-102](file://src/ui/PostProcessDock.cpp#L37-L102)
- [PostProcessDock.cpp:104-204](file://src/ui/PostProcessDock.cpp#L104-L204)

### SectionDock：剖切面控制

`SectionDock` 提供剖切面的启用、轴向、位置和翻转控制。实际剖切平面由 `OSGWidget` 计算和应用，面板只负责用户输入和状态同步。

外部可通过 `setSectionEnabled` 显式开启剖切，使弹出面板时即可看到效果。

**本节来源**
- [SectionDock.h:12-36](file://src/ui/SectionDock.h#L12-L36)
- [SectionDock.cpp:13-40](file://src/ui/SectionDock.cpp#L13-L40)
- [SectionDock.cpp:42-131](file://src/ui/SectionDock.cpp#L42-L131)

## 架构总览

Dock 面板的生命周期由 `MainWindow` 统一管理。主窗口创建所有面板、设置唯一 `objectName`、限制停靠区域、加入 View 菜单、建立标签页关系、设置最小宽度，并在退出时保存窗口与 Dock 布局。

```mermaid
classDiagram
class MainWindow {
+setupDockWidgets()
+resizeDocks(docks, widths, orientation)
+restoreWindow()
+saveWindow()
}
class QDockWidget {
+setObjectName(name)
+setAllowedAreas(areas)
+toggleViewAction()
+setMinimumWidth(width)
}
class ModelInfoDock
class SceneTreeDock
class PreProcessDock
class PostProcessDock
class SectionDock
MainWindow --> ModelInfoDock : "创建并停靠"
MainWindow --> SceneTreeDock : "创建并停靠"
MainWindow --> PreProcessDock : "创建并标签化"
MainWindow --> PostProcessDock : "创建并标签化"
MainWindow --> SectionDock : "创建并标签化"
ModelInfoDock --|> QDockWidget
SceneTreeDock --|> QDockWidget
PreProcessDock --|> QDockWidget
PostProcessDock --|> QDockWidget
SectionDock --|> QDockWidget
```

**图表来源**
- [MainWindow.cpp:313-450](file://src/ui/MainWindow.cpp#L313-L450)
- [ModelInfoDock.h:20-78](file://src/ui/ModelInfoDock.h#L20-L78)
- [SceneTreeDock.h:11-52](file://src/ui/SceneTreeDock.h#L11-L52)
- [PreProcessDock.h:13-46](file://src/ui/PreProcessDock.h#L13-L46)
- [PostProcessDock.h:15-47](file://src/ui/PostProcessDock.h#L15-L47)
- [SectionDock.h:12-36](file://src/ui/SectionDock.h#L12-L36)

**本节来源**
- [MainWindow.cpp:313-450](file://src/ui/MainWindow.cpp#L313-L450)

## 详细组件分析

### ModelInfoDock 生命周期与语言切换

`ModelInfoDock` 的生命周期包括：

1. 构造时调用 `setupUI`，创建 `QTreeWidget` 并设置表头列宽。
2. 根据资源类型调用对应的 `update*` 或 `show*` 方法填充信息。
3. 每次填充前调用 `clearInfo` 清空旧内容，并记录新的 `m_rebuild` 回调。
4. 语言切换时 `changeEvent` 重译标题、菜单项和表头，再执行 `m_rebuild` 重建内容。

为避免语言切换期间捕获的对象被提前释放，`updateNodeInfo`、`showImageInfo`、`showRasterInfo` 使用 `osg::observer_ptr` 保护 OSG 对象指针。

```mermaid
flowchart TD
Start["调用 updateInfo 或 show* 方法"] --> Clear["clearInfo 清空树并清空 m_rebuild"]
Clear --> Build["按资源类型添加分组与键值"]
Build --> SaveRebuild["保存 m_rebuild 回调"]
SaveRebuild --> LanguageChange{"是否语言切换?"}
LanguageChange --> |是| Retranslate["retranslateUI 重译标题和表头"]
Retranslate --> ExecuteRebuild["执行 m_rebuild 重建内容"]
LanguageChange --> |否| End["结束"]
ExecuteRebuild --> End
```

**图表来源**
- [ModelInfoDock.cpp:14-48](file://src/ui/ModelInfoDock.cpp#L14-L48)
- [ModelInfoDock.cpp:121-127](file://src/ui/ModelInfoDock.cpp#L121-L127)
- [ModelInfoDock.cpp:131-164](file://src/ui/ModelInfoDock.cpp#L131-L164)
- [ModelInfoDock.cpp:166-209](file://src/ui/ModelInfoDock.cpp#L166-L209)
- [ModelInfoDock.cpp:213-277](file://src/ui/ModelInfoDock.cpp#L213-L277)

**本节来源**
- [ModelInfoDock.cpp:14-48](file://src/ui/ModelInfoDock.cpp#L14-L48)
- [ModelInfoDock.cpp:121-127](file://src/ui/ModelInfoDock.cpp#L121-L127)
- [ModelInfoDock.cpp:131-164](file://src/ui/ModelInfoDock.cpp#L131-L164)
- [ModelInfoDock.cpp:166-209](file://src/ui/ModelInfoDock.cpp#L166-L209)
- [ModelInfoDock.cpp:213-277](file://src/ui/ModelInfoDock.cpp#L213-L277)

### SceneTreeDock 数据流与选择同步

`SceneTreeDock` 的数据流如下：

1. `updateTree` 保存当前展开集合与选中节点。
2. 屏蔽选择信号，避免重建过程中触发递归刷新。
3. 清空模型并重建场景树。
4. 首次加载默认展开三层，之后恢复用户展开状态。
5. 恢复选中节点，展开祖先链并滚动到可见区域。
6. 用户点击或键盘导航时发出 `nodeSelected` 信号。

```mermaid
sequenceDiagram
participant Caller as "调用方"
participant Tree as "SceneTreeDock"
participant Model as "QStandardItemModel"
participant View as "QTreeView"
Caller->>Tree : updateTree(node)
Tree->>Tree : collectExpanded()
Tree->>Tree : currentSelectedNode()
Tree->>View : 屏蔽选择信号
Tree->>Model : resetModel()
Tree->>Model : buildTree(node, root)
Tree->>View : expandToDepth(3) 或 restoreExpanded()
Tree->>View : setCurrentIndex(selected)
View-->>Tree : currentChanged
Tree-->>Caller : nodeSelected(node)
```

**图表来源**
- [SceneTreeDock.cpp:84-142](file://src/ui/SceneTreeDock.cpp#L84-L142)
- [SceneTreeDock.cpp:158-193](file://src/ui/SceneTreeDock.cpp#L158-L193)
- [SceneTreeDock.cpp:205-249](file://src/ui/SceneTreeDock.cpp#L205-L249)
- [SceneTreeDock.cpp:251-299](file://src/ui/SceneTreeDock.cpp#L251-L299)

**本节来源**
- [SceneTreeDock.cpp:84-142](file://src/ui/SceneTreeDock.cpp#L84-L142)
- [SceneTreeDock.cpp:158-193](file://src/ui/SceneTreeDock.cpp#L158-L193)
- [SceneTreeDock.cpp:205-249](file://src/ui/SceneTreeDock.cpp#L205-L249)
- [SceneTreeDock.cpp:251-299](file://src/ui/SceneTreeDock.cpp#L251-L299)

### PreProcessDock 特效控制流程

`PreProcessDock` 的每个特效行都遵循相同模式：

1. 首次构建时把默认参数写入 `PreProcessManager`。
2. 从管理器读取当前值初始化滑杆。
3. 启用复选框切换特效开关，并禁用其他特效以实现单选预览。
4. 滑杆变化时更新管理器参数并刷新 UI 标签。
5. 需要立即渲染时调用 `OSGWidget::ensurePreProcessInitialized()` 和 `update()`。

```mermaid
flowchart TD
Build["buildUi 构建特效组"] --> FirstBuild{"首次构建?"}
FirstBuild --> |是| SetDefault["写入默认参数到管理器"]
FirstBuild --> |否| ReadCurrent["从管理器读取当前参数"]
SetDefault --> InitSlider["初始化滑杆与标签"]
ReadCurrent --> InitSlider
InitSlider --> Toggle{"启用复选框"}
Toggle --> |打开| EnableEffect["启用当前特效并禁用其他特效"]
Toggle --> |关闭| DisableEffect["禁用当前特效"]
EnableEffect --> UpdateOSG["确保前处理初始化并请求渲染"]
DisableEffect --> UpdateOSG
UpdateOSG --> Slider{"滑杆变化"}
Slider --> |是| UpdateParam["更新管理器参数并刷新标签"]
UpdateParam --> UpdateOSG
Slider --> |否| End["结束"]
```

**图表来源**
- [PreProcessDock.cpp:72-238](file://src/ui/PreProcessDock.cpp#L72-L238)
- [PreProcessDock.cpp:240-387](file://src/ui/PreProcessDock.cpp#L240-L387)

**本节来源**
- [PreProcessDock.cpp:72-238](file://src/ui/PreProcessDock.cpp#L72-L238)
- [PreProcessDock.cpp:240-387](file://src/ui/PreProcessDock.cpp#L240-L387)

### PostProcessDock 滤镜控制流程

`PostProcessDock` 与前处理面板结构相似，区别在于：

- 使用 `PostProcessManager` 管理滤镜。
- 不强制单选，多个滤镜可同时启用。
- 启用或参数变化时调用 `forcePostProcessRefresh()` 或 `update()`。

```mermaid
flowchart TD
Build["buildUi 构建滤镜组"] --> FirstBuild{"首次构建?"}
FirstBuild --> |是| SetDefault["写入默认参数到管理器"]
FirstBuild --> |否| ReadCurrent["从管理器读取当前参数"]
SetDefault --> InitSlider["初始化滑杆与标签"]
ReadCurrent --> InitSlider
InitSlider --> Toggle{"启用复选框"}
Toggle --> |打开| EnableFilter["启用滤镜"]
Toggle --> |关闭| DisableFilter["禁用滤镜"]
EnableFilter --> Refresh["请求后处理刷新"]
DisableFilter --> Refresh
Refresh --> Slider{"滑杆变化"}
Slider --> |是| UpdateParam["更新管理器参数并刷新标签"]
UpdateParam --> Render["按需请求渲染"]
Slider --> |否| End["结束"]
```

**图表来源**
- [PostProcessDock.cpp:37-102](file://src/ui/PostProcessDock.cpp#L37-L102)
- [PostProcessDock.cpp:104-204](file://src/ui/PostProcessDock.cpp#L104-L204)

**本节来源**
- [PostProcessDock.cpp:37-102](file://src/ui/PostProcessDock.cpp#L37-L102)
- [PostProcessDock.cpp:104-204](file://src/ui/PostProcessDock.cpp#L104-L204)

### SectionDock 剖切面控制流程

`SectionDock` 的剖切面控制流程如下：

1. 构造时创建控件并绑定事件。
2. 启用复选框控制剖切开关。
3. 轴向下拉框设置剖切轴。
4. 位置滑杆设置剖切偏移。
5. 翻转复选框控制剖切方向。
6. 每次参数变化后更新平面位置标签。

```mermaid
sequenceDiagram
participant User as "用户"
participant Panel as "SectionDock"
participant OSG as "OSGWidget"
User->>Panel : 勾选启用
Panel->>OSG : setSectionEnabled(true)
User->>Panel : 修改轴向
Panel->>OSG : setSectionAxis(axis)
User->>Panel : 拖动位置
Panel->>OSG : setSectionOffset(offset)
User->>Panel : 勾选翻转
Panel->>OSG : setSectionFlipped(flipped)
Panel->>Panel : updateValueLabel()
```

**图表来源**
- [SectionDock.cpp:42-131](file://src/ui/SectionDock.cpp#L42-L131)

**本节来源**
- [SectionDock.cpp:42-131](file://src/ui/SectionDock.cpp#L42-L131)

## 依赖关系分析

Dock 面板之间的耦合度较低，主要通过以下方式与系统交互：

| 组件 | 主要依赖 | 通信方式 |
|---|---|---|
| ModelInfoDock | OSG 节点、模型信息、GDAL 数据 | 直接调用更新接口 |
| SceneTreeDock | OSG 节点 | 信号 `nodeSelected` |
| PreProcessDock | `PreProcessManager`、`OSGWidget` | 管理器接口 + 渲染更新 |
| PostProcessDock | `PostProcessManager`、`OSGWidget` | 管理器接口 + 渲染更新 |
| SectionDock | `OSGWidget` | 剖切面接口 |

```mermaid
graph LR
SceneTreeDock --> |"nodeSelected"| MainWindow
ModelInfoDock --> |"updateInfo / show*"| MainWindow
PreProcessDock --> |"参数与开关"| PreManager
PostProcessDock --> |"参数与开关"| PostManager
SectionDock --> |"剖切面"| OSGWidget
PreProcessDock --> |"渲染更新"| OSGWidget
PostProcessDock --> |"渲染更新"| OSGWidget
```

**图表来源**
- [SceneTreeDock.h:22-23](file://src/ui/SceneTreeDock.h#L22-L23)
- [PreProcessDock.h:39-45](file://src/ui/PreProcessDock.h#L39-L45)
- [PostProcessDock.h:43-46](file://src/ui/PostProcessDock.h#L43-L46)
- [SectionDock.h:30-35](file://src/ui/SectionDock.h#L30-L35)

**本节来源**
- [SceneTreeDock.h:22-23](file://src/ui/SceneTreeDock.h#L22-L23)
- [PreProcessDock.h:39-45](file://src/ui/PreProcessDock.h#L39-L45)
- [PostProcessDock.h:43-46](file://src/ui/PostProcessDock.h#L43-L46)
- [SectionDock.h:30-35](file://src/ui/SectionDock.h#L30-L35)

## 性能与刷新策略

Dock 面板在刷新方面采用以下优化策略：

- **ModelInfoDock**：语言切换时只重建必要内容，并使用 `m_rebuild` 缓存填充逻辑，避免重复复制大数据。
- **SceneTreeDock**：重建前保存展开集合，重建后恢复；使用 `QSignalBlocker` 防止选择信号引发无限递归。
- **PreProcessDock / PostProcessDock**：首次构建时才写入默认参数，后续重建从管理器读取当前值，避免重复初始化。
- **SectionDock**：仅在参数变化时更新标签，避免频繁重绘。
- **MainWindow**：为所有 Dock 设置最小宽度，避免布局恢复后面板过窄导致内容不可读。

**本节来源**
- [ModelInfoDock.cpp:121-127](file://src/ui/ModelInfoDock.cpp#L121-L127)
- [SceneTreeDock.cpp:84-142](file://src/ui/SceneTreeDock.cpp#L84-L142)
- [PreProcessDock.cpp:240-387](file://src/ui/PreProcessDock.cpp#L240-L387)
- [PostProcessDock.cpp:104-204](file://src/ui/PostProcessDock.cpp#L104-L204)
- [SectionDock.cpp:120-131](file://src/ui/SectionDock.cpp#L120-L131)
- [MainWindow.cpp:443-450](file://src/ui/MainWindow.cpp#L443-L450)

## 故障排查

### 语言切换后标题或内容未更新

各 Dock 面板均重写 `changeEvent`，检测 `QEvent::LanguageChange` 并重译标题、菜单项及内部文本。若发现未更新，检查对应面板的 `changeEvent` 是否调用了 `tr()` 和重建逻辑。

**本节来源**
- [ModelInfoDock.cpp:34-58](file://src/ui/ModelInfoDock.cpp#L34-L58)
- [SceneTreeDock.cpp:144-156](file://src/ui/SceneTreeDock.cpp#L144-L156)
- [PreProcessDock.cpp:58-70](file://src/ui/PreProcessDock.cpp#L58-L70)
- [PostProcessDock.cpp:23-35](file://src/ui/PostProcessDock.cpp#L23-L35)
- [SectionDock.cpp:29-40](file://src/ui/SectionDock.cpp#L29-L40)

### 场景树重建后展开状态丢失

`SceneTreeDock` 在重建前调用 `collectExpanded` 保存展开节点指针，重建后调用 `restoreExpanded` 恢复。若展开状态异常，检查 `Qt::UserRole` 是否正确存储节点指针。

**本节来源**
- [SceneTreeDock.cpp:84-142](file://src/ui/SceneTreeDock.cpp#L84-L142)
- [SceneTreeDock.cpp:158-193](file://src/ui/SceneTreeDock.cpp#L158-L193)
- [SceneTreeDock.cpp:205-249](file://src/ui/SceneTreeDock.cpp#L205-L249)

### 前处理特效无法生效

确认 `PreProcessDock` 已调用 `ensurePreProcessInitialized()`，且 `OSGWidget` 不为空。同时检查特效是否被其他特效的单选逻辑禁用。

**本节来源**
- [PreProcessDock.cpp:187-218](file://src/ui/PreProcessDock.cpp#L187-L218)
- [PreProcessDock.cpp:324-348](file://src/ui/PreProcessDock.cpp#L324-L348)

### 剖切面开关与菜单状态不一致

`MainWindow` 将 `sectionPlaneAction` 与 `SectionDock` 的可见性双向同步，并使用 `QSignalBlocker` 避免循环触发。若状态不一致，检查 `visibilityChanged` 连接和 `setSectionEnabled` 调用。

**本节来源**
- [MainWindow.cpp:378-401](file://src/ui/MainWindow.cpp#L378-L401)
- [SectionDock.cpp:21-27](file://src/ui/SectionDock.cpp#L21-L27)

## 结论

PicModelViewerTool 的 Dock 面板组件采用统一的 Qt Dock 架构，由 `MainWindow` 集中管理生命周期、布局、主题图标和菜单集成。各面板职责清晰：

- `ModelInfoDock` 负责多类型资源信息的树形展示。
- `SceneTreeDock` 负责场景树浏览与节点选择。
- `PreProcessDock` 和 `PostProcessDock` 分别管理前后处理特效与滤镜。
- `SectionDock` 提供剖切面控制。

面板之间耦合度低，主要通过信号槽、管理器对象和 `OSGWidget` 接口通信。语言切换、展开状态保持、渲染刷新和布局恢复均有明确实现。新增 Dock 面板时应遵循现有命名、最小宽度、语言重译和布局恢复规范。

## 附录：自定义Dock开发指南

### 基本结构

自定义 Dock 应继承 `QDockWidget`，并在构造函数中完成 UI 初始化。若涉及国际化，需重写 `changeEvent` 处理语言切换。

### 生命周期规范

1. 构造时创建 UI。
2. 由 `MainWindow::setupDockWidgets` 创建实例。
3. 设置唯一 `objectName`。
4. 设置允许的停靠区域。
5. 加入 View 菜单。
6. 如需与其他 Dock 同区域，使用 `tabifyDockWidget`。
7. 设置最小宽度。
8. 退出时由 `SettingsService::saveWindow` 保存布局。

### 布局规范

- 使用 `QScrollArea` 包裹可滚动内容。
- 使用 `QGroupBox` 分组相关控件。
- 使用 `QVBoxLayout` 作为主布局。
- 为长文本控件设置固定宽度或提示。
- 避免在窄面板中使用过长标题。

### 数据绑定模式

- 只读信息：直接调用更新接口。
- 可编辑参数：通过管理器对象读写。
- 渲染相关：调用 `OSGWidget` 的更新接口。
- 语言切换：保存重建回调或从管理器读取当前值。

### 示例流程

```mermaid
flowchart TD
Create["MainWindow 创建 Dock"] --> Name["设置 objectName"]
Name --> Area["设置停靠区域"]
Area --> Menu["加入 View 菜单"]
Menu --> Tab["可选：tabifyDockWidget"]
Tab --> MinWidth["设置最小宽度"]
MinWidth --> Use["业务逻辑使用"]
Use --> Save["退出时保存布局"]
```

**图表来源**
- [MainWindow.cpp:313-450](file://src/ui/MainWindow.cpp#L313-L450)

**本节来源**
- [MainWindow.cpp:313-450](file://src/ui/MainWindow.cpp#L313-L450)
- [ModelInfoDock.cpp:14-48](file://src/ui/ModelInfoDock.cpp#L14-L48)
- [PreProcessDock.cpp:58-70](file://src/ui/PreProcessDock.cpp#L58-L70)
- [PostProcessDock.cpp:23-35](file://src/ui/PostProcessDock.cpp#L23-L35)
- [SectionDock.cpp:29-40](file://src/ui/SectionDock.cpp#L29-L40)