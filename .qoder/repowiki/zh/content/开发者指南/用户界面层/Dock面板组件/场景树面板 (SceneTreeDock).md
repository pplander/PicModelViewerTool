# 场景树面板 (SceneTreeDock)

<cite>
**本文引用的文件**   
- [SceneTreeDock.h](file://src/ui/SceneTreeDock.h)
- [SceneTreeDock.cpp](file://src/ui/SceneTreeDock.cpp)
- [OSGWidget.h](file://src/render/OSGWidget.h)
- [MainWindowNav.cpp](file://src/ui/MainWindowNav.cpp)
- [MainWindow.cpp](file://src/ui/MainWindow.cpp)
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

## 简介

SceneTreeDock 是模型查看器中的“场景树”面板，负责把 OSG 场景图以 Qt 树形控件的形式展示给用户。它提供节点名称与类型信息、父子层次展示、点击选择、展开折叠状态保持、语言切换后文本重建、以及通过信号与主窗口、三维视图、属性面板和节点编辑器联动。

该面板不直接持有渲染逻辑，而是通过 `updateTree`、`selectNode`、`clearTree` 等接口与 OSG 场景数据同步；用户交互通过 `nodeSelected` 信号向外暴露，由主窗口统一协调高亮、属性更新和编辑器刷新。

## 项目结构

SceneTreeDock 位于 UI 层，属于 Dock 面板之一，由主窗口创建并加入左侧或右侧停靠区域。它与渲染层的 OSGWidget 通过主窗口的信号槽进行松耦合协作。

```mermaid
graph TB
MainWindow["主窗口<br/>MainWindow"] --> SceneTreeDock["场景树面板<br/>SceneTreeDock"]
MainWindow --> OSGWidget["三维视图<br/>OSGWidget"]
MainWindow --> ModelInfoDock["模型信息面板"]
MainWindow --> NodeEditorDock["节点编辑器面板"]
SceneTreeDock --> |"nodeSelected 信号"| MainWindow
OSGWidget --> |"nodeClicked 信号"| MainWindow
MainWindow --> |"selectNode / updateTree"| SceneTreeDock
MainWindow --> |"selectNode / clearSelection"| OSGWidget
```

**图表来源**   
- [MainWindow.cpp:328-335](file://src/ui/MainWindow.cpp#L328-L335)
- [MainWindowNav.cpp:292-340](file://src/ui/MainWindowNav.cpp#L292-L340)
- [SceneTreeDock.h:11-23](file://src/ui/SceneTreeDock.h#L11-L23)

**章节来源**   
- [SceneTreeDock.h:1-53](file://src/ui/SceneTreeDock.h#L1-L53)
- [SceneTreeDock.cpp:20-59](file://src/ui/SceneTreeDock.cpp#L20-L59)
- [MainWindow.cpp:328-335](file://src/ui/MainWindow.cpp#L328-L335)
- [MainWindowNav.cpp:292-340](file://src/ui/MainWindowNav.cpp#L292-L340)

## 核心组件

SceneTreeDock 的核心职责可以归纳为：

| 职责 | 说明 |
|---|---|
| 场景树构建 | 从 OSG 根节点递归遍历，生成 QStandardItemModel 行，包含节点名称与类型 |
| 节点选择 | 支持点击选择、键盘导航选择、程序化选中，并通过信号通知外部 |
| 展开折叠状态 | 保存并恢复用户展开的节点集合，避免撤销、重做、语言切换后丢失上下文 |
| 表头布局 | 名称列拉伸占满，类型列固定宽度，并在模型清空后重新应用 |
| 国际化 | 语言切换时重建标题、菜单项和节点文本 |
| 与 OSG 同步 | 接收根节点后重建树，过滤高亮覆盖层节点 |
| 对外接口 | `updateTree`、`clearTree`、`selectNode`、`nodeSelected` |

**章节来源**   
- [SceneTreeDock.h:15-42](file://src/ui/SceneTreeDock.h#L15-L42)
- [SceneTreeDock.cpp:26-82](file://src/ui/SceneTreeDock.cpp#L26-L82)
- [SceneTreeDock.cpp:84-142](file://src/ui/SceneTreeDock.cpp#L84-L142)

## 架构总览

SceneTreeDock 采用“UI 面板 + 数据模型 + 信号桥接”的结构：

- UI 层使用 `QTreeView` 配合 `QStandardItemModel` 展示两列：节点名称、节点类型。
- 数据层通过 `Qt::UserRole` 存储 OSG 节点指针，用于选择、查找、展开状态恢复。
- 控制层由 `updateTree` 驱动完整重建，`buildTree` 完成递归遍历，`findIndexForNode` 完成按指针查找。
- 集成层通过主窗口连接 `nodeSelected` 与 `OSGWidget::nodeClicked`，实现三维视图与场景树的双向同步。

```mermaid
classDiagram
class SceneTreeDock {
+SceneTreeDock(parent)
+updateTree(node)
+clearTree()
+selectNode(node)
+nodeSelected(node)
-setupUI()
-applyHeaderLayout()
-resetModel()
-buildTree(node, parentItem)
-onItemClicked(index)
-findIndexForNode(node, parent)
-collectExpanded(expanded)
-restoreExpanded(expanded)
-currentSelectedNode()
-m_treeView
-m_model
-m_initialExpanded
-m_lastRoot
}
class QTreeView {
+clicked(index)
+selectionModel()
}
class QStandardItemModel {
+setHorizontalHeaderLabels(labels)
+removeRows(start, count)
+setHeaderData(column, orientation, data)
+invisibleRootItem()
+rowCount(parent)
+index(row, column, parent)
+data(index, role)
}
class OSGWidget {
+HIGHLIGHT_NODE_MASK
+getSceneData()
+selectNode(node)
+clearSelection()
+nodeClicked(node)
}
SceneTreeDock --> QTreeView : "显示"
SceneTreeDock --> QStandardItemModel : "绑定"
SceneTreeDock --> OSGWidget : "过滤高亮覆盖层"
```

**图表来源**   
- [SceneTreeDock.h:11-52](file://src/ui/SceneTreeDock.h#L11-L52)
- [SceneTreeDock.cpp:26-82](file://src/ui/SceneTreeDock.cpp#L26-L82)
- [SceneTreeDock.cpp:205-249](file://src/ui/SceneTreeDock.cpp#L205-L249)
- [OSGWidget.h:179-185](file://src/render/OSGWidget.h#L179-L185)

## 详细组件分析

### 场景树构建与遍历算法

`buildTree` 是场景树构建的核心递归函数。其处理流程如下：

1. 若传入节点为空，直接返回。
2. 过滤高亮覆盖层节点：当节点掩码等于 `OSGWidget::HIGHLIGHT_NODE_MASK` 时跳过，避免把渲染辅助节点写入场景树。
3. 提取节点名称：空名称显示为本地化的“(unnamed)”，否则转换为 QString。
4. 提取类型字符串：优先使用 `className()`，失败时回退为 “Node”。
5. 创建名称列与类型列条目，并把 OSG 节点指针以 `quintptr` 形式存入名称条目的 `Qt::UserRole`。
6. 将两列加入父项。
7. 若节点可转为 `osg::Group`，则遍历子节点并递归构建。

```mermaid
flowchart TD
Start(["进入 buildTree"]) --> CheckNull{"节点为空?"}
CheckNull --> |是| Return(["返回"])
CheckNull --> |否| CheckMask{"节点掩码等于高亮覆盖层掩码?"}
CheckMask --> |是| Return
CheckMask --> |否| GetName["获取节点名称<br/>空名称使用本地化占位符"]
GetName --> GetType["获取类型字符串<br/>优先 className()"]
GetType --> CreateItems["创建名称列与类型列条目"]
CreateItems --> StorePtr["把节点指针存入 Qt::UserRole"]
StorePtr --> AppendRow["加入父项"]
AppendRow --> IsGroup{"是否为 osg::Group?"}
IsGroup --> |是| LoopChildren["遍历子节点并递归"]
IsGroup --> |否| End(["结束当前分支"])
LoopChildren --> End
```

**图表来源**   
- [SceneTreeDock.cpp:205-249](file://src/ui/SceneTreeDock.cpp#L205-L249)
- [OSGWidget.h:184-185](file://src/render/OSGWidget.h#L184-L185)

时间复杂度方面，`buildTree` 对每个场景节点访问一次，整体为 O(N)，其中 N 为场景图中参与构建的节点数。空间复杂度取决于模型行数与递归深度，最坏情况下与场景深度成正比。

**章节来源**   
- [SceneTreeDock.cpp:205-249](file://src/ui/SceneTreeDock.cpp#L205-L249)
- [OSGWidget.h:184-185](file://src/render/OSGWidget.h#L184-L185)

### 场景图同步机制

SceneTreeDock 通过 `updateTree` 接收 OSG 根节点并完成同步。同步过程包括：

1. 记录最后根节点，供语言切换后重建使用。
2. 收集当前已展开节点集合，键为节点指针。
3. 保存当前选中节点。
4. 使用 `QSignalBlocker` 屏蔽选择信号，防止重建过程中触发 `currentChanged`，进而引发主窗口再次调用选中处理、提交撤销命令、触发 `indexChanged`、再刷新场景树的无限递归。
5. 清空模型行并重置表头文本。
6. 若根节点非空，调用 `buildTree` 构建场景树。
7. 首次加载默认展开三层，之后恢复用户展开状态。
8. 若存在选中节点，先展开祖先链保证可见，再设置当前项并滚动到可视区域。

```mermaid
sequenceDiagram
participant Main as "主窗口"
participant Tree as "SceneTreeDock"
participant Model as "QStandardItemModel"
participant View as "QTreeView"
Main->>Tree : updateTree(根节点)
Tree->>Tree : collectExpanded()
Tree->>Tree : currentSelectedNode()
Tree->>View : 屏蔽选择信号
Tree->>Model : resetModel()
Tree->>Tree : buildTree(根节点, 不可见根项)
alt 首次加载
Tree->>View : expandToDepth(3)
else 非首次加载
Tree->>Tree : restoreExpanded()
end
Tree->>View : 展开祖先链并设置当前项
Tree->>View : scrollTo(确保可见)
```

**图表来源**   
- [SceneTreeDock.cpp:84-134](file://src/ui/SceneTreeDock.cpp#L84-L134)
- [SceneTreeDock.cpp:158-193](file://src/ui/SceneTreeDock.cpp#L158-L193)
- [SceneTreeDock.cpp:195-203](file://src/ui/SceneTreeDock.cpp#L195-L203)

同步触发点主要来自主窗口：

- 三维视图场景变化时，主窗口调用 `updateTree`。
- 节点编辑器修改节点后，主窗口刷新场景树并选中包装节点。
- 撤销栈发生变化时，主窗口刷新场景树，并检查当前选中节点是否仍在场景中。

**章节来源**   
- [SceneTreeDock.cpp:84-142](file://src/ui/SceneTreeDock.cpp#L84-L142)
- [MainWindowNav.cpp:265-340](file://src/ui/MainWindowNav.cpp#L265-L340)

### 节点选择与交互逻辑

SceneTreeDock 支持以下选择方式：

| 交互方式 | 行为 |
|---|---|
| 鼠标点击 | 触发 `onItemClicked`，读取 `Qt::UserRole` 中的节点指针并发射 `nodeSelected` |
| 键盘导航 | 监听 `selectionModel()->currentChanged`，从名称列读取节点指针并发射 `nodeSelected` |
| 程序化选中 | 调用 `selectNode`，通过 `findIndexForNode` 查找索引并设置当前项 |
| 清除选中 | 传入空节点时清空选择 |

选择结果由主窗口统一处理：三维视图选中节点时同步到场景树、属性面板和节点编辑器；场景树选中节点时同步到三维视图高亮、属性面板和节点编辑器。

```mermaid
sequenceDiagram
participant User as "用户"
participant Tree as "SceneTreeDock"
participant Main as "主窗口"
participant OSG as "OSGWidget"
participant Info as "模型信息面板"
participant Editor as "节点编辑器面板"
User->>Tree : 点击节点
Tree->>Tree : onItemClicked(index)
Tree->>Main : nodeSelected(node)
Main->>OSG : selectNode(node)
Main->>Info : updateNodeInfo(node)
Main->>Editor : setNode(node)
Note over Tree,OSG : 双向同步：三维视图拾取也会同步回场景树
```

**图表来源**   
- [SceneTreeDock.cpp:40-56](file://src/ui/SceneTreeDock.cpp#L40-L56)
- [SceneTreeDock.cpp:251-263](file://src/ui/SceneTreeDock.cpp#L251-L263)
- [SceneTreeDock.cpp:265-277](file://src/ui/SceneTreeDock.cpp#L265-L277)
- [MainWindowNav.cpp:292-322](file://src/ui/MainWindowNav.cpp#L292-L322)

**章节来源**   
- [SceneTreeDock.cpp:40-56](file://src/ui/SceneTreeDock.cpp#L40-L56)
- [SceneTreeDock.cpp:251-277](file://src/ui/SceneTreeDock.cpp#L251-L277)
- [MainWindowNav.cpp:292-322](file://src/ui/MainWindowNav.cpp#L292-L322)

### 展开折叠与上下文保持

场景树在重建前会收集所有已展开节点的指针，重建后恢复。这样可以在以下场景保持用户体验：

- 撤销、重做导致场景图结构变化后，用户之前展开的位置仍然展开。
- 语言切换后，场景树按新语言重建，但展开状态不丢失。

展开状态收集与恢复均基于 `Qt::UserRole` 中存储的节点指针，因此即使模型重建，也能正确匹配。

```mermaid
flowchart TD
Before(["重建前"]) --> Collect["collectExpanded()<br/>遍历模型并收集已展开节点指针"]
Collect --> Rebuild["resetModel() + buildTree()"]
Rebuild --> Restore["restoreExpanded()<br/>根据指针恢复展开"]
Restore --> After(["重建后"])
```

**图表来源**   
- [SceneTreeDock.cpp:88-115](file://src/ui/SceneTreeDock.cpp#L88-L115)
- [SceneTreeDock.cpp:158-193](file://src/ui/SceneTreeDock.cpp#L158-L193)

**章节来源**   
- [SceneTreeDock.cpp:88-115](file://src/ui/SceneTreeDock.cpp#L88-L115)
- [SceneTreeDock.cpp:158-193](file://src/ui/SceneTreeDock.cpp#L158-L193)

### 国际化与界面布局

SceneTreeDock 在语言切换事件中：

- 更新 Dock 标题。
- 同步 View 菜单中的显示/隐藏项文本。
- 调用 `updateTree` 按当前语言重建场景树，因为节点名称、类型、占位符“(unnamed)”和表头文本只在建树时写入。

表头布局方面，名称列设置为拉伸模式，类型列设置为固定宽度，并在每次清空模型后重新应用，避免因列数变化导致 QHeaderView 分区表重建而丢失逐列设置。

**章节来源**   
- [SceneTreeDock.cpp:61-82](file://src/ui/SceneTreeDock.cpp#L61-L82)
- [SceneTreeDock.cpp:144-156](file://src/ui/SceneTreeDock.cpp#L144-L156)

### 与渲染引擎的集成模式

SceneTreeDock 不直接操作 OpenGL 或 OSG 渲染管线，而是通过以下方式与渲染层协作：

- 过滤高亮覆盖层节点：使用 `OSGWidget::HIGHLIGHT_NODE_MASK` 判断，避免把渲染辅助 Geode 写入场景树。
- 选择同步：主窗口将 `nodeSelected` 映射为 `OSGWidget::selectNode`，由渲染层负责高亮显示。
- 场景数据同步：主窗口在场景变化、节点编辑、撤销重做时调用 `updateTree`。

```mermaid
graph LR
SceneTreeDock["SceneTreeDock"] --> |"nodeSelected"| MainWindow["MainWindow"]
MainWindow --> |"selectNode"| OSGWidget["OSGWidget"]
OSGWidget --> |"nodeClicked"| MainWindow
MainWindow --> |"updateTree"| SceneTreeDock
```

**图表来源**   
- [SceneTreeDock.cpp:209-213](file://src/ui/SceneTreeDock.cpp#L209-L213)
- [MainWindowNav.cpp:292-340](file://src/ui/MainWindowNav.cpp#L292-L340)
- [OSGWidget.h:179-185](file://src/render/OSGWidget.h#L179-L185)

**章节来源**   
- [SceneTreeDock.cpp:209-213](file://src/ui/SceneTreeDock.cpp#L209-L213)
- [MainWindowNav.cpp:292-340](file://src/ui/MainWindowNav.cpp#L292-L340)
- [OSGWidget.h:179-185](file://src/render/OSGWidget.h#L179-L185)

### 高级功能现状说明

以下能力在当前实现中未直接提供，但可通过扩展点接入：

| 功能 | 当前状态 | 扩展建议 |
|---|---|---|
| 搜索过滤 | 未实现 | 可在 `QStandardItemModel` 上增加过滤器，或在 `updateTree` 前对节点名称做匹配 |
| 多选 | 未启用 | 当前选择行为为单行选择，如需多选可调整 `selectionBehavior` 并扩展 `nodeSelected` 为多节点信号 |
| 右键菜单 | 未实现 | 可连接 `QTreeView` 的 `customContextMenuRequested`，结合 `findIndexForNode` 弹出操作菜单 |
| 节点可见性控制 | 由主窗口 Edit 菜单提供 | 通过 `VisibilityCommand` 修改节点掩码，场景树仍显示但渲染隐藏 |
| 高亮显示 | 由 OSGWidget 负责 | 场景树仅反映选择，高亮几何由渲染层维护 |
| 懒加载 | 未实现 | 可按层级延迟构建子项，适合超大场景图 |
| 虚拟滚动 | 未实现 | 当前使用 `QStandardItemModel`，大数据集建议改用自定义 `QAbstractItemModel` |
| 自定义节点类型 | 类型字符串来自 `className()` | 可扩展类型映射，为特定 OSG 子类提供更友好名称 |

**章节来源**   
- [SceneTreeDock.cpp:36-38](file://src/ui/SceneTreeDock.cpp#L36-L38)
- [SceneTreeDock.cpp:215-227](file://src/ui/SceneTreeDock.cpp#L215-L227)
- [MainWindowNav.cpp:381-425](file://src/ui/MainWindowNav.cpp#L381-L425)

## 依赖关系分析

SceneTreeDock 的直接依赖包括：

- Qt：`QDockWidget`、`QTreeView`、`QStandardItemModel`、`QSet`、`QEvent`、`QSignalBlocker`。
- OSG：`osg::Node`、`osg::Group`。
- 渲染层常量：`OSGWidget::HIGHLIGHT_NODE_MASK`。
- 主窗口：通过信号槽间接依赖，负责选择同步、场景同步、撤销重做同步。

```mermaid
graph TB
SceneTreeDock["SceneTreeDock"] --> QtCore["Qt 核心与 GUI"]
SceneTreeDock --> OSGNode["osg::Node"]
SceneTreeDock --> OSGGroup["osg::Group"]
SceneTreeDock --> OSGWidgetConst["OSGWidget::HIGHLIGHT_NODE_MASK"]
SceneTreeDock --> MainWindow["MainWindow"]
MainWindow --> OSGWidget["OSGWidget"]
```

**图表来源**   
- [SceneTreeDock.h:3-9](file://src/ui/SceneTreeDock.h#L3-L9)
- [SceneTreeDock.cpp:1-18](file://src/ui/SceneTreeDock.cpp#L1-L18)
- [MainWindowNav.cpp:292-340](file://src/ui/MainWindowNav.cpp#L292-L340)

**章节来源**   
- [SceneTreeDock.h:3-9](file://src/ui/SceneTreeDock.h#L3-L9)
- [SceneTreeDock.cpp:1-18](file://src/ui/SceneTreeDock.cpp#L1-L18)
- [MainWindowNav.cpp:292-340](file://src/ui/MainWindowNav.cpp#L292-L340)

## 性能考量

当前实现的性能特征如下：

- **全量重建**：`updateTree` 每次都会清空模型行并重新遍历整个场景图。对于中等规模场景表现良好，但对超大数据集可能产生明显卡顿。
- **递归遍历**：`buildTree` 对每个节点执行一次访问，时间复杂度 O(N)。
- **按指针查找**：`findIndexForNode` 在最坏情况下需要遍历模型，时间复杂度 O(M)，其中 M 为模型项数。
- **展开状态保存**：`collectExpanded` 与 `restoreExpanded` 各遍历一次模型，额外开销为 O(M)。
- **信号屏蔽**：使用 `QSignalBlocker` 避免重建期间选择信号引发的递归刷新，防止栈溢出。

优化方向：

1. **懒加载**：仅在用户展开某节点时构建其子项，减少初始构建成本。
2. **自定义模型**：继承 `QAbstractItemModel`，实现按需数据请求，便于后续引入虚拟滚动。
3. **增量更新**：对比新旧场景图差异，只增删改变化的节点，避免全量重建。
4. **缓存索引**：为常用节点建立指针到索引的映射，降低 `findIndexForNode` 的线性查找成本。
5. **批量操作**：使用 `beginInsertRows`、`endInsertRows` 等模型通知接口，减少视图重绘次数。

[本节为通用性能指导，不直接分析具体代码文件]

## 故障排查指南

常见问题及定位方法：

| 问题 | 可能原因 | 排查位置 |
|---|---|---|
| 场景树重建后无限刷新并栈溢出 | 重建期间选择信号被误触发，导致主窗口再次调用选中处理 | [SceneTreeDock.cpp:94-99](file://src/ui/SceneTreeDock.cpp#L94-L99) |
| 语言切换后节点名称未更新 | 名称、类型、占位符只在建树时写入 | [SceneTreeDock.cpp:144-156](file://src/ui/SceneTreeDock.cpp#L144-L156) |
| 表头宽度异常 | 模型清空后未重新应用列宽布局 | [SceneTreeDock.cpp:72-82](file://src/ui/SceneTreeDock.cpp#L72-L82) |
| 高亮覆盖层出现在场景树 | 节点掩码判断错误或使用按位与而非相等比较 | [SceneTreeDock.cpp:209-213](file://src/ui/SceneTreeDock.cpp#L209-L213) |
| 撤销重做后选中节点不在场景中 | 选中节点已被删除，需清理选择 | [MainWindowNav.cpp:336-360](file://src/ui/MainWindowNav.cpp#L336-L360) |
| 场景树无法定位选中节点 | `findIndexForNode` 递归查找失败 | [SceneTreeDock.cpp:279-298](file://src/ui/SceneTreeDock.cpp#L279-L298) |

**章节来源**   
- [SceneTreeDock.cpp:72-82](file://src/ui/SceneTreeDock.cpp#L72-L82)
- [SceneTreeDock.cpp:94-99](file://src/ui/SceneTreeDock.cpp#L94-L99)
- [SceneTreeDock.cpp:144-156](file://src/ui/SceneTreeDock.cpp#L144-L156)
- [SceneTreeDock.cpp:209-213](file://src/ui/SceneTreeDock.cpp#L209-L213)
- [SceneTreeDock.cpp:279-298](file://src/ui/SceneTreeDock.cpp#L279-L298)
- [MainWindowNav.cpp:336-360](file://src/ui/MainWindowNav.cpp#L336-L360)

## 结论

SceneTreeDock 是一个职责清晰、耦合合理的场景树面板。它以 `QTreeView` 和 `QStandardItemModel` 为基础，通过递归遍历 OSG 场景图生成可视化列表，并通过信号与主窗口、三维视图、属性面板和节点编辑器协同工作。

当前实现重点解决了以下关键问题：

- 高亮覆盖层节点不会进入场景树。
- 语言切换后界面文本与展开状态正确重建。
- 撤销、重做和场景变化时避免选择信号引发的无限递归。
- 首次加载默认展开三层，提升新用户上手体验。

未来可根据实际场景规模引入懒加载、自定义模型、增量更新和虚拟滚动，以支撑更大规模的场景图。同时可补充搜索过滤、右键菜单和多选能力，使场景树面板更贴近专业建模工具的使用习惯。

[本节为总结性内容，不直接分析具体代码文件]