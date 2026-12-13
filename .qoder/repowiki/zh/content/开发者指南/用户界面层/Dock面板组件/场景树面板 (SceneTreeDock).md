# 场景树面板 (SceneTreeDock)

<cite>
**本文引用的文件**   
- [SceneTreeDock.h](file://src/ui/SceneTreeDock.h)
- [SceneTreeDock.cpp](file://src/ui/SceneTreeDock.cpp)
- [EditCommand.h](file://src/commands/EditCommand.h)
- [EditCommand.cpp](file://src/commands/EditCommand.cpp)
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

SceneTreeDock 是模型查看器中的“场景树”面板，负责把 OSG 场景图以 Qt 树形控件的形式展示给用户。它提供节点名称与类型信息、父子层次展示、点击选择、展开折叠状态保持、语言切换后文本重建，以及通过信号与主窗口、三维视图、属性面板和节点编辑器联动。

当前实现已扩展为四列表头：节点名称列、类型列、可见性控制列和展开折叠列。可见性采用三态系统，区分“可见”“自身隐藏”和“被祖先隐藏”，并在用户点击被父级遮住的子节点时，智能收集需要一并显示的祖先节点。展开折叠列通过箭头图标提供显式交互入口，右键菜单同时支持显示/隐藏与展开/折叠操作。所有可见性变更都通过 `VisibilityCommand` 进入撤销栈，保证撤销重做后场景树图标与渲染结果一致。

该面板不直接持有渲染逻辑，而是通过 `updateTree`、`selectNode`、`clearTree` 等接口与 OSG 场景数据同步；用户交互通过 `nodeSelected` 和 `nodeVisibilityToggled` 信号向外暴露，由主窗口统一协调高亮、属性更新、编辑器刷新和撤销命令提交。

## 项目结构

SceneTreeDock 位于 UI 层，属于 Dock 面板之一，由主窗口创建并加入左侧或右侧停靠区域。它与渲染层的 OSGWidget 通过主窗口的信号槽进行松耦合协作。

```mermaid
graph TB
MainWindow["主窗口<br/>MainWindow"] --> SceneTreeDock["场景树面板<br/>SceneTreeDock"]
MainWindow --> OSGWidget["三维视图<br/>OSGWidget"]
MainWindow --> ModelInfoDock["模型信息面板"]
MainWindow --> NodeEditorDock["节点编辑器面板"]
SceneTreeDock --> |"nodeSelected / nodeVisibilityToggled 信号"| MainWindow
OSGWidget --> |"nodeClicked 信号"| MainWindow
MainWindow --> |"selectNode / updateTree"| SceneTreeDock
MainWindow --> |"selectNode / clearSelection"| OSGWidget
```

**图表来源**   
- [MainWindow.cpp:328-335](file://src/ui/MainWindow.cpp#L328-L335)
- [MainWindowNav.cpp:292-340](file://src/ui/MainWindowNav.cpp#L292-L340)
- [SceneTreeDock.h:11-23](file://src/ui/SceneTreeDock.h#L11-L23)

**章节来源**   
- [SceneTreeDock.h:1-99](file://src/ui/SceneTreeDock.h#L1-L99)
- [SceneTreeDock.cpp:65-116](file://src/ui/SceneTreeDock.cpp#L65-L116)
- [MainWindow.cpp:328-335](file://src/ui/MainWindow.cpp#L328-L335)
- [MainWindowNav.cpp:292-340](file://src/ui/MainWindowNav.cpp#L292-L340)

## 核心组件

SceneTreeDock 的核心职责可以归纳为：

| 职责 | 说明 |
|---|---|
| 场景树构建 | 从 OSG 根节点递归遍历，生成 QStandardItemModel 行，包含节点名称、类型、可见性图标和展开折叠图标 |
| 节点选择 | 支持点击选择、键盘导航选择、程序化选中，并通过 `nodeSelected` 信号通知外部 |
| 可见性控制 | 三态可见性系统（Visible、HiddenSelf、HiddenByAncestor），点小眼睛或右键菜单触发 `nodeVisibilityToggled` |
| 展开折叠 | 展开/折叠列提供箭头图标，支持点击切换、右键菜单切换、键盘展开和 `expandToDepth` 批量展开 |
| 上下文保持 | 保存并恢复用户展开的节点集合，避免撤销、重做、语言切换后丢失上下文 |
| 表头布局 | 名称列拉伸占满，类型列固定宽度，可见性与展开列为窄图标列，并在模型清空后重新应用 |
| 国际化 | 语言切换时重建标题、菜单项和节点文本 |
| 与 OSG 同步 | 接收根节点后重建树，过滤高亮覆盖层节点 |
| 对外接口 | `updateTree`、`clearTree`、`selectNode`、`createContextMenu`、`nodeSelected`、`nodeVisibilityToggled` |

**章节来源**   
- [SceneTreeDock.h:18-56](file://src/ui/SceneTreeDock.h#L18-L56)
- [SceneTreeDock.cpp:71-116](file://src/ui/SceneTreeDock.cpp#L71-L116)
- [SceneTreeDock.cpp:149-210](file://src/ui/SceneTreeDock.cpp#L149-L210)

## 架构总览

SceneTreeDock 采用“UI 面板 + 数据模型 + 信号桥接”的结构：

- UI 层使用 `QTreeView` 配合 `QStandardItemModel` 展示四列：节点名称、节点类型、可见性小眼睛图标、展开折叠箭头图标。
- 数据层通过 `Qt::UserRole` 存储 OSG 节点指针，用于选择、查找、展开状态恢复；通过自定义 role `kVisibilityStateRole` 存储三态可见性状态。
- 控制层由 `updateTree` 驱动完整重建，`buildTree` 完成递归遍历，`findIndexForNode` 完成按指针查找，`requestVisibilityToggle` 和 `toggleExpanded` 处理用户交互。
- 集成层通过主窗口连接 `nodeSelected`、`nodeVisibilityToggled` 与 `OSGWidget::nodeClicked`，实现三维视图与场景树的双向同步，并把可见性变更包装为 `VisibilityCommand` 提交到撤销栈。

```mermaid
classDiagram
class SceneTreeDock {
+SceneTreeDock(parent)
+updateTree(node)
+clearTree()
+selectNode(node)
+createContextMenu(index)
+nodeSelected(node)
+nodeVisibilityToggled(node, visible, ancestorsToShow)
-setupUI()
-applyHeaderLayout()
-resetModel()
-buildTree(node, parentItem, ancestorsVisible)
-onItemClicked(index)
-requestVisibilityToggle(index)
-toggleExpanded(nameIndex)
-updateExpandCell(nameIndex, expanded)
-syncExpandIcons(parent)
-hiddenAncestorsOf(nameIndex)
-findIndexForNode(node, parent)
-collectExpanded(expanded)
-restoreExpanded(expanded)
-currentSelectedNode()
-m_treeView
-m_model
-m_initialExpanded
-m_lastRoot
}
class VisibilityState {
<<enumeration>>
Visible
HiddenSelf
HiddenByAncestor
}
class QTreeView {
+clicked(index)
+expanded(index)
+collapsed(index)
+selectionModel()
+customContextMenuRequested(pos)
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
class VisibilityCommand {
+VisibilityCommand(node, visible, parent)
+undo()
+redo()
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
SceneTreeDock --> VisibilityCommand : "通过信号交给外部"
SceneTreeDock --> OSGWidget : "过滤高亮覆盖层"
```

**图表来源**   
- [SceneTreeDock.h:14-98](file://src/ui/SceneTreeDock.h#L14-L98)
- [SceneTreeDock.cpp:71-116](file://src/ui/SceneTreeDock.cpp#L71-L116)
- [SceneTreeDock.cpp:273-371](file://src/ui/SceneTreeDock.cpp#L273-L371)
- [EditCommand.h:119-131](file://src/commands/EditCommand.h#L119-L131)
- [OSGWidget.h:179-185](file://src/render/OSGWidget.h#L179-L185)

## 详细组件分析

### 场景树构建与遍历算法

`buildTree` 是场景树构建的核心递归函数。其处理流程如下：

1. 若传入节点为空，直接返回。
2. 过滤高亮覆盖层节点：当节点掩码等于 `OSGWidget::HIGHLIGHT_NODE_MASK` 时跳过，避免把渲染辅助节点写入场景树。
3. 提取节点名称：空名称显示为本地化的“(unnamed)”，否则转换为 QString。
4. 提取类型字符串：优先使用 `className()`，失败时回退为 “Node”。
5. 计算可见性状态：根据节点自身 `NodeMask` 是否为 0 判断是否自身隐藏，再结合传入的 `ancestorsVisible` 判断是否被祖先遮住，得到三态 `VisibilityState`。
6. 创建名称列、类型列、可见性列和展开折叠列条目，并把 OSG 节点指针以 `quintptr` 形式存入名称条目的 `Qt::UserRole`。
7. 可见性列设置对应图标、居中对齐、不可编辑，并把三态值存入 `kVisibilityStateRole`。
8. 展开折叠列只对真正可展开的分组设置箭头图标，叶子节点留空。
9. 若节点不可见，名称列和类型列使用灰色画笔置灰。
10. 将四列加入父项。
11. 若节点可转为非 Geode 的 `osg::Group`，则遍历子节点并递归构建，同时把当前节点的 `effectiveVisible` 传给子节点。

```mermaid
flowchart TD
Start(["进入 buildTree"]) --> CheckNull{"节点为空?"}
CheckNull --> |是| Return(["返回"])
CheckNull --> |否| CheckMask{"节点掩码等于高亮覆盖层掩码?"}
CheckMask --> |是| Return
CheckMask --> |否| GetName["获取节点名称<br/>空名称使用本地化占位符"]
GetName --> GetType["获取类型字符串<br/>优先 className()"]
GetType --> CalcVis["计算三态可见性<br/>Visible / HiddenSelf / HiddenByAncestor"]
CalcVis --> CreateItems["创建名称列、类型列、可见性列、展开列条目"]
CreateItems --> StorePtr["把节点指针存入 Qt::UserRole"]
StorePtr --> SetVisIcon["设置可见性图标与自定义 role"]
SetVisIcon --> SetExpandIcon["设置展开折叠图标<br/>仅对非 Geode Group"]
SetExpandIcon --> AppendRow["加入父项"]
AppendRow --> IsGroup{"是否为可展开 Group?"}
IsGroup --> |是| LoopChildren["遍历子节点并递归"]
IsGroup --> |否| End(["结束当前分支"])
LoopChildren --> End
```

**图表来源**   
- [SceneTreeDock.cpp:273-371](file://src/ui/SceneTreeDock.cpp#L273-L371)
- [OSGWidget.h:184-185](file://src/render/OSGWidget.h#L184-L185)

时间复杂度方面，`buildTree` 对每个场景节点访问一次，整体为 O(N)，其中 N 为场景图中参与构建的节点数。空间复杂度取决于模型行数与递归深度，最坏情况下与场景深度成正比。

**章节来源**   
- [SceneTreeDock.cpp:273-371](file://src/ui/SceneTreeDock.cpp#L273-L371)
- [OSGWidget.h:184-185](file://src/render/OSGWidget.h#L184-L185)

### 三态可见性系统与祖先智能处理

可见性列通过 `VisibilityState` 枚举表达三种状态：

- `Visible`：节点自身 `NodeMask` 非 0，且祖先链全部可见。
- `HiddenSelf`：节点自身 `NodeMask` 为 0，即用户显式隐藏了该节点。
- `HiddenByAncestor`：节点自身 `NodeMask` 非 0，但某个祖先的 `NodeMask` 为 0，因此不参与渲染。

三种状态分别对应三个图标：睁眼、划掉的眼睛、灰色睁眼。名称列和类型列在节点不可见时使用灰色画笔，让用户在不展开的情况下也能看出哪些节点不参与渲染。

当用户点击被祖先遮住的子节点的小眼睛时，`requestVisibilityToggle` 会调用 `hiddenAncestorsOf` 向上遍历祖先链，收集所有 `NodeMask` 为 0 的祖先，并按自顶向下顺序放入 `ancestorsToShow` 列表。随后发射 `nodeVisibilityToggled(node, true, ancestorsToShow)`，由外部负责把这些祖先一并显示。这样用户只需点一下被遮住的子节点，就能顺带把隐藏的父级打开，无需逐层上溯。

```mermaid
flowchart TD
Click(["点击可见性列"]) --> GetState["读取 kVisibilityStateRole"]
GetState --> Decision{"状态是什么?"}
Decision --> |Visible| Hide["请求隐藏<br/>visible=false"]
Decision --> |HiddenSelf| Show["请求显示<br/>visible=true"]
Decision --> |HiddenByAncestor| Show
Show --> CollectAncestors["hiddenAncestorsOf()<br/>向上收集 NodeMask=0 的祖先"]
CollectAncestors --> Emit["emit nodeVisibilityToggled(node, true, ancestorsToShow)"]
Hide --> Emit
Emit --> External["外部 push VisibilityCommand<br/>并提交到撤销栈"]
External --> Rebuild["indexChanged 触发重建树<br/>刷新可见性图标"]
```

**图表来源**   
- [SceneTreeDock.cpp:396-410](file://src/ui/SceneTreeDock.cpp#L396-L410)
- [SceneTreeDock.cpp:458-469](file://src/ui/SceneTreeDock.cpp#L458-L469)
- [EditCommand.cpp:227-246](file://src/commands/EditCommand.cpp#L227-L246)

**章节来源**   
- [SceneTreeDock.h:27-37](file://src/ui/SceneTreeDock.h#L27-L37)
- [SceneTreeDock.cpp:305-334](file://src/ui/SceneTreeDock.cpp#L305-L334)
- [SceneTreeDock.cpp:396-410](file://src/ui/SceneTreeDock.cpp#L396-L410)
- [SceneTreeDock.cpp:458-469](file://src/ui/SceneTreeDock.cpp#L458-L469)
- [EditCommand.cpp:227-246](file://src/commands/EditCommand.cpp#L227-L246)

### 展开折叠列与箭头图标同步

展开折叠列只在节点是真正的分组且拥有子节点时显示箭头。Geode 虽然派生自 Group，但其 children 是 Drawable，不能作为 Node 递归，因此会被排除，避免场景树里出现无法编辑的假行。

箭头图标初始为“点击展开”，后续由 `QTreeView` 的 `expanded` 和 `collapsed` 信号回调 `updateExpandCell` 同步成实际状态。由于键盘导航和 `expandToDepth` 不会一定触发这些信号，`updateTree` 在恢复展开状态后会调用 `syncExpandIcons` 兜底遍历整棵树，确保图标与视图状态一致。

叶子节点没有展开语义，`toggleExpanded` 会提前返回，右键菜单中展开动作也会相应置灰。

```mermaid
sequenceDiagram
participant User as "用户"
participant Tree as "SceneTreeDock"
participant View as "QTreeView"
participant Model as "QStandardItemModel"
User->>Tree : 点击展开列
Tree->>Tree : toggleExpanded(nameIndex)
Tree->>View : setExpanded(index, !isExpanded)
View-->>Tree : expanded(index)
Tree->>Model : updateExpandCell(index, true)
Note over Tree,Model : 键盘展开 / expandToDepth 也走 syncExpandIcons 兜底
```

**图表来源**   
- [SceneTreeDock.cpp:412-447](file://src/ui/SceneTreeDock.cpp#L412-L447)
- [SceneTreeDock.cpp:199-200](file://src/ui/SceneTreeDock.cpp#L199-L200)

**章节来源**   
- [SceneTreeDock.cpp:336-351](file://src/ui/SceneTreeDock.cpp#L336-L351)
- [SceneTreeDock.cpp:412-447](file://src/ui/SceneTreeDock.cpp#L412-L447)

### 右键菜单与节点操作

右键菜单通过 `onContextMenuRequested` 捕获鼠标位置，解析出命中行的节点，先切当前项让高亮和属性面板跟随右键目标，再通过 `findIndexForNode` 重新解析索引，最后调用 `createContextMenu` 生成菜单。

菜单包含两个动作：

- **显示/隐藏节点**：根据当前三态可见性决定文案，触发时发射 `nodeVisibilityToggled`，并把预先计算的 `hiddenAncestors` 一起传递。即使菜单打开期间树被重建，节点指针仍然有效，语义保持一致。
- **展开/折叠节点**：根据当前展开状态决定文案，仅在节点有子节点时启用，触发时按节点指针重新解析索引并调用 `toggleExpanded`。

菜单对象由 `createContextMenu` 返回，调用方负责 `exec` 后 `delete`；测试可以直接调用以避免模态循环。

```mermaid
flowchart TD
RightClick(["右键点击"]) --> HitTest["indexAt(pos) 解析命中行"]
HitTest --> GetCurrent["setCurrentIndex 切当前项"]
GetCurrent --> FreshIndex["findIndexForNode 重新解析索引"]
FreshIndex --> CreateMenu["createContextMenu(index)"]
CreateMenu --> AddActions["添加显示/隐藏动作<br/>添加展开/折叠动作"]
AddActions --> Exec["menu->exec(globalPos)"]
Exec --> Trigger["动作触发 -> emit nodeVisibilityToggled<br/>或 toggleExpanded"]
```

**图表来源**   
- [SceneTreeDock.cpp:471-529](file://src/ui/SceneTreeDock.cpp#L471-L529)

**章节来源**   
- [SceneTreeDock.cpp:471-529](file://src/ui/SceneTreeDock.cpp#L471-L529)

### 场景图同步机制

SceneTreeDock 通过 `updateTree` 接收 OSG 根节点并完成同步。同步过程包括：

1. 记录最后根节点，供语言切换后重建使用。
2. 收集当前已展开节点集合，键为节点指针。
3. 保存当前选中节点。
4. 使用 `QSignalBlocker` 屏蔽选择信号，防止重建过程中触发 `currentChanged`，进而引发主窗口再次调用选中处理、提交撤销命令、触发 `indexChanged`、再刷新场景树的无限递归。
5. 清空模型行并重置表头文本，保留四列避免 QHeaderView 分区表重建导致列宽丢失。
6. 若根节点非空，调用 `buildTree` 构建场景树。
7. 首次加载默认展开三层，之后恢复用户展开状态。
8. 若存在选中节点，先展开祖先链保证可见，再设置当前项并滚动到可视区域。
9. 恢复展开状态后兜底同步一次箭头图标。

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
Tree->>View : syncExpandIcons()
```

**图表来源**   
- [SceneTreeDock.cpp:149-202](file://src/ui/SceneTreeDock.cpp#L149-L202)
- [SceneTreeDock.cpp:226-261](file://src/ui/SceneTreeDock.cpp#L226-L261)
- [SceneTreeDock.cpp:438-447](file://src/ui/SceneTreeDock.cpp#L438-L447)

同步触发点主要来自主窗口：

- 三维视图场景变化时，主窗口调用 `updateTree`。
- 节点编辑器修改节点后，主窗口刷新场景树并选中包装节点。
- 撤销栈发生变化时，主窗口刷新场景树，并检查当前选中节点是否仍在场景中。

**章节来源**   
- [SceneTreeDock.cpp:149-210](file://src/ui/SceneTreeDock.cpp#L149-L210)
- [MainWindowNav.cpp:265-340](file://src/ui/MainWindowNav.cpp#L265-L340)

### 节点选择与交互逻辑

SceneTreeDock 支持以下选择方式：

| 交互方式 | 行为 |
|---|---|
| 鼠标点击名称列 | 触发 `onItemClicked`，读取 `Qt::UserRole` 中的节点指针并发射 `nodeSelected` |
| 鼠标点击可见性列 | 触发 `requestVisibilityToggle`，发射 `nodeVisibilityToggled` |
| 鼠标点击展开列 | 触发 `toggleExpanded`，切换展开状态 |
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
User->>Tree : 点击名称列
Tree->>Tree : onItemClicked(index)
Tree->>Main : nodeSelected(node)
Main->>OSG : selectNode(node)
Main->>Info : updateNodeInfo(node)
Main->>Editor : setNode(node)
Note over Tree,OSG : 双向同步：三维视图拾取也会同步回场景树
```

**图表来源**   
- [SceneTreeDock.cpp:373-394](file://src/ui/SceneTreeDock.cpp#L373-L394)
- [SceneTreeDock.cpp:531-543](file://src/ui/SceneTreeDock.cpp#L531-L543)
- [MainWindowNav.cpp:292-322](file://src/ui/MainWindowNav.cpp#L292-L322)

**章节来源**   
- [SceneTreeDock.cpp:373-394](file://src/ui/SceneTreeDock.cpp#L373-L394)
- [SceneTreeDock.cpp:531-543](file://src/ui/SceneTreeDock.cpp#L531-L543)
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
- [SceneTreeDock.cpp:153-180](file://src/ui/SceneTreeDock.cpp#L153-L180)
- [SceneTreeDock.cpp:226-261](file://src/ui/SceneTreeDock.cpp#L226-L261)

**章节来源**   
- [SceneTreeDock.cpp:153-180](file://src/ui/SceneTreeDock.cpp#L153-L180)
- [SceneTreeDock.cpp:226-261](file://src/ui/SceneTreeDock.cpp#L226-L261)

### 国际化与界面布局

SceneTreeDock 在语言切换事件中：

- 更新 Dock 标题。
- 同步 View 菜单中的显示/隐藏项文本。
- 调用 `updateTree` 按当前语言重建场景树，因为节点名称、类型、占位符“(unnamed)”和表头文本只在建树时写入。

表头布局方面，名称列设置为拉伸模式，类型列设置为固定宽度，可见性与展开列设置为固定窄列，并在每次清空模型后重新应用，避免因列数变化导致 QHeaderView 分区表重建而丢失逐列设置。

**章节来源**   
- [SceneTreeDock.cpp:212-224](file://src/ui/SceneTreeDock.cpp#L212-L224)
- [SceneTreeDock.cpp:118-147](file://src/ui/SceneTreeDock.cpp#L118-L147)

### 与渲染引擎的集成模式

SceneTreeDock 不直接操作 OpenGL 或 OSG 渲染管线，而是通过以下方式与渲染层协作：

- 过滤高亮覆盖层节点：使用 `OSGWidget::HIGHLIGHT_NODE_MASK` 判断，避免把渲染辅助 Geode 写入场景树。
- 选择同步：主窗口将 `nodeSelected` 映射为 `OSGWidget::selectNode`，由渲染层负责高亮显示。
- 可见性同步：主窗口将 `nodeVisibilityToggled` 包装为 `VisibilityCommand` 提交到撤销栈，`redo` 时修改节点 `NodeMask`，`undo` 时还原旧掩码。
- 场景数据同步：主窗口在场景变化、节点编辑、撤销重做时调用 `updateTree`。

```mermaid
graph LR
SceneTreeDock["SceneTreeDock"] --> |"nodeSelected / nodeVisibilityToggled"| MainWindow["MainWindow"]
MainWindow --> |"selectNode"| OSGWidget["OSGWidget"]
MainWindow --> |"push VisibilityCommand"| UndoStack["撤销栈"]
UndoStack --> |"redo/undo"| OSGNode["osg::Node"]
OSGWidget --> |"nodeClicked"| MainWindow
MainWindow --> |"updateTree"| SceneTreeDock
```

**图表来源**   
- [SceneTreeDock.cpp:396-410](file://src/ui/SceneTreeDock.cpp#L396-L410)
- [EditCommand.cpp:227-246](file://src/commands/EditCommand.cpp#L227-L246)
- [MainWindowNav.cpp:292-340](file://src/ui/MainWindowNav.cpp#L292-L340)
- [OSGWidget.h:179-185](file://src/render/OSGWidget.h#L179-L185)

**章节来源**   
- [SceneTreeDock.cpp:396-410](file://src/ui/SceneTreeDock.cpp#L396-L410)
- [EditCommand.cpp:227-246](file://src/commands/EditCommand.cpp#L227-L246)
- [MainWindowNav.cpp:292-340](file://src/ui/MainWindowNav.cpp#L292-L340)
- [OSGWidget.h:179-185](file://src/render/OSGWidget.h#L179-L185)

### 高级功能现状说明

以下能力在当前实现中未直接提供，但可通过扩展点接入：

| 功能 | 当前状态 | 扩展建议 |
|---|---|---|
| 搜索过滤 | 未实现 | 可在 `QStandardItemModel` 上增加过滤器，或在 `updateTree` 前对节点名称做匹配 |
| 多选 | 未启用 | 当前选择行为为单行选择，如需多选可调整 `selectionBehavior` 并扩展 `nodeSelected` 为多节点信号 |
| 右键菜单 | 已实现 | 支持显示/隐藏与展开/折叠，动作触发即生效，可见性经 `VisibilityCommand` 进入撤销栈 |
| 节点可见性控制 | 已实现 | 三态可见性系统，点小眼睛或右键菜单触发 `nodeVisibilityToggled`，祖先智能处理 |
| 高亮显示 | 由 OSGWidget 负责 | 场景树仅反映选择，高亮几何由渲染层维护 |
| 懒加载 | 未实现 | 可按层级延迟构建子项，适合超大场景图 |
| 虚拟滚动 | 未实现 | 当前使用 `QStandardItemModel`，大数据集建议改用自定义 `QAbstractItemModel` |
| 自定义节点类型 | 类型字符串来自 `className()` | 可扩展类型映射，为特定 OSG 子类提供更友好名称 |

**章节来源**   
- [SceneTreeDock.cpp:373-394](file://src/ui/SceneTreeDock.cpp#L373-L394)
- [SceneTreeDock.cpp:493-529](file://src/ui/SceneTreeDock.cpp#L493-L529)
- [MainWindowNav.cpp:381-425](file://src/ui/MainWindowNav.cpp#L381-L425)

## 依赖关系分析

SceneTreeDock 的直接依赖包括：

- Qt：`QDockWidget`、`QTreeView`、`QStandardItemModel`、`QSet`、`QEvent`、`QSignalBlocker`、`QMenu`、`QAction`、`QIcon`、`QBrush`。
- OSG：`osg::Node`、`osg::Group`。
- 渲染层常量：`OSGWidget::HIGHLIGHT_NODE_MASK`。
- 撤销命令：`VisibilityCommand`，用于包装可见性变更并支持撤销重做。
- 主窗口：通过信号槽间接依赖，负责选择同步、场景同步、撤销重做同步。

```mermaid
graph TB
SceneTreeDock["SceneTreeDock"] --> QtCore["Qt 核心与 GUI"]
SceneTreeDock --> OSGNode["osg::Node"]
SceneTreeDock --> OSGGroup["osg::Group"]
SceneTreeDock --> OSGWidgetConst["OSGWidget::HIGHLIGHT_NODE_MASK"]
SceneTreeDock --> EditCommand["VisibilityCommand"]
SceneTreeDock --> MainWindow["MainWindow"]
MainWindow --> OSGWidget["OSGWidget"]
```

**图表来源**   
- [SceneTreeDock.h:3-10](file://src/ui/SceneTreeDock.h#L3-L10)
- [SceneTreeDock.cpp:1-23](file://src/ui/SceneTreeDock.cpp#L1-L23)
- [EditCommand.h:119-131](file://src/commands/EditCommand.h#L119-L131)
- [MainWindowNav.cpp:292-340](file://src/ui/MainWindowNav.cpp#L292-L340)

**章节来源**   
- [SceneTreeDock.h:3-10](file://src/ui/SceneTreeDock.h#L3-L10)
- [SceneTreeDock.cpp:1-23](file://src/ui/SceneTreeDock.cpp#L1-L23)
- [EditCommand.h:119-131](file://src/commands/EditCommand.h#L119-L131)
- [MainWindowNav.cpp:292-340](file://src/ui/MainWindowNav.cpp#L292-L340)

## 性能考量

当前实现的性能特征如下：

- **全量重建**：`updateTree` 每次都会清空模型行并重新遍历整个场景图。对于中等规模场景表现良好，但对超大数据集可能产生明显卡顿。
- **递归遍历**：`buildTree` 对每个节点执行一次访问，时间复杂度 O(N)。
- **按指针查找**：`findIndexForNode` 在最坏情况下需要遍历模型，时间复杂度 O(M)，其中 M 为模型项数。
- **展开状态保存**：`collectExpanded` 与 `restoreExpanded` 各遍历一次模型，额外开销为 O(M)。
- **祖先链收集**：`hiddenAncestorsOf` 沿父链向上遍历，单次开销与祖先深度成正比。
- **信号屏蔽**：使用 `QSignalBlocker` 避免重建期间选择信号引发的递归刷新，防止栈溢出。
- **图标同步**：`syncExpandIcons` 在重建后兜底遍历整棵树，避免依赖信号时序。

优化方向：

1. **懒加载**：仅在用户展开某节点时构建其子项，减少初始构建成本。
2. **自定义模型**：继承 `QAbstractItemModel`，实现按需数据请求，便于后续引入虚拟滚动。
3. **增量更新**：对比新旧场景图差异，只增删改变化的节点，避免全量重建。
4. **缓存索引**：为常用节点建立指针到索引的映射，降低 `findIndexForNode` 的线性查找成本。
5. **批量操作**：使用 `beginInsertRows`、`endInsertRows` 等模型通知接口，减少视图重绘次数。
6. **祖先缓存**：对频繁操作的节点缓存祖先链，减少重复向上遍历。

[本节为通用性能指导，不直接分析具体代码文件]

## 故障排查指南

常见问题及定位方法：

| 问题 | 可能原因 | 排查位置 |
|---|---|---|
| 场景树重建后无限刷新并栈溢出 | 重建期间选择信号被误触发，导致主窗口再次调用选中处理 | [SceneTreeDock.cpp:159-163](file://src/ui/SceneTreeDock.cpp#L159-L163) |
| 语言切换后节点名称未更新 | 名称、类型、占位符只在建树时写入 | [SceneTreeDock.cpp:220-221](file://src/ui/SceneTreeDock.cpp#L220-L221) |
| 表头宽度异常 | 模型清空后未重新应用列宽布局 | [SceneTreeDock.cpp:138-147](file://src/ui/SceneTreeDock.cpp#L138-L147) |
| 高亮覆盖层出现在场景树 | 节点掩码判断错误或使用按位与而非相等比较 | [SceneTreeDock.cpp:278-282](file://src/ui/SceneTreeDock.cpp#L278-L282) |
| 撤销重做后选中节点不在场景中 | 选中节点已被删除，需清理选择 | [MainWindowNav.cpp:336-360](file://src/ui/MainWindowNav.cpp#L336-L360) |
| 场景树无法定位选中节点 | `findIndexForNode` 递归查找失败 | [SceneTreeDock.cpp:545-564](file://src/ui/SceneTreeDock.cpp#L545-L564) |
| 可见性图标未刷新 | `VisibilityCommand` 未提交或未触发重建树 | [EditCommand.cpp:227-246](file://src/commands/EditCommand.cpp#L227-L246) |
| 被祖先遮住的子节点点击无效 | 未正确收集祖先链或外部未处理 `ancestorsToShow` | [SceneTreeDock.cpp:407-409](file://src/ui/SceneTreeDock.cpp#L407-L409) |
| 展开箭头与视图状态不一致 | 键盘展开或 `expandToDepth` 未触发 `expanded()` 信号 | [SceneTreeDock.cpp:199-200](file://src/ui/SceneTreeDock.cpp#L199-L200) |
| 右键菜单展开动作置灰 | 节点无子节点或被识别为 Geode | [SceneTreeDock.cpp:516-519](file://src/ui/SceneTreeDock.cpp#L516-L519) |

**章节来源**   
- [SceneTreeDock.cpp:138-147](file://src/ui/SceneTreeDock.cpp#L138-L147)
- [SceneTreeDock.cpp:159-163](file://src/ui/SceneTreeDock.cpp#L159-L163)
- [SceneTreeDock.cpp:220-221](file://src/ui/SceneTreeDock.cpp#L220-L221)
- [SceneTreeDock.cpp:278-282](file://src/ui/SceneTreeDock.cpp#L278-L282)
- [SceneTreeDock.cpp:407-409](file://src/ui/SceneTreeDock.cpp#L407-L409)
- [SceneTreeDock.cpp:545-564](file://src/ui/SceneTreeDock.cpp#L545-L564)
- [EditCommand.cpp:227-246](file://src/commands/EditCommand.cpp#L227-L246)
- [MainWindowNav.cpp:336-360](file://src/ui/MainWindowNav.cpp#L336-L360)

## 结论

SceneTreeDock 是一个职责清晰、耦合合理的场景树面板。它以 `QTreeView` 和 `QStandardItemModel` 为基础，通过递归遍历 OSG 场景图生成可视化列表，并通过信号与主窗口、三维视图、属性面板和节点编辑器协同工作。

当前实现重点解决了以下关键问题：

- 高亮覆盖层节点不会进入场景树。
- 语言切换后界面文本与展开状态正确重建。
- 撤销、重做和场景变化时避免选择信号引发的无限递归。
- 首次加载默认展开三层，提升新用户上手体验。
- 三态可见性系统准确反映节点自身隐藏与被祖先隐藏的区别。
- 点击被祖先遮住的子节点时智能收集并显示隐藏的祖先。
- 展开折叠列提供显式箭头图标，与视图状态保持同步。
- 右键菜单支持显示/隐藏与展开/折叠，可见性变更通过 `VisibilityCommand` 进入撤销栈。

未来可根据实际场景规模引入懒加载、自定义模型、增量更新和虚拟滚动，以支撑更大规模的场景图。同时可补充搜索过滤和多选能力，使场景树面板更贴近专业建模工具的使用习惯。