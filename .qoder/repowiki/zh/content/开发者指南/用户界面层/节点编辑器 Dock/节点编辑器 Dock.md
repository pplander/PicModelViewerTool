# 节点编辑器 Dock

<cite>
**本文档引用的文件**   
- [NodeEditorDock.h](file://src/ui/NodeEditorDock.h)
- [NodeEditorDock.cpp](file://src/ui/NodeEditorDock.cpp)
- [NodeEditorContext.h](file://src/ui/editor/NodeEditorContext.h)
- [TransformPage.h](file://src/ui/editor/TransformPage.h)
- [TransformPage.cpp](file://src/ui/editor/TransformPage.cpp)
- [MaterialPage.h](file://src/ui/editor/MaterialPage.h)
- [MaterialPage.cpp](file://src/ui/editor/MaterialPage.cpp)
- [TexturePage.h](file://src/ui/editor/TexturePage.h)
- [TexturePage.cpp](file://src/ui/editor/TexturePage.cpp)
- [MeshPage.h](file://src/ui/editor/MeshPage.h)
- [MeshPage.cpp](file://src/ui/editor/MeshPage.cpp)
- [SceneOptionsPage.h](file://src/ui/editor/SceneOptionsPage.h)
- [SceneOptionsPage.cpp](file://src/ui/editor/SceneOptionsPage.cpp)
</cite>

## 目录

1. [简介](#简介)
2. [项目结构](#项目结构)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与交互特性](#性能与交互特性)
8. [故障排查指南](#故障排查指南)
9. [结论](#结论)
10. [附录：自定义编辑页面开发指南](#附录自定义编辑页面开发指南)

## 简介

节点编辑器 Dock 是模型查看器中用于编辑 OSG 场景图节点的属性面板。它把“当前编辑目标”“撤销重做栈”“场景视图刷新回调”等全局语义收敛到单一上下文，再把具体编辑逻辑拆分为五个独立编辑页面：变换、材质、纹理、网格和场景选项。

该组件的核心职责包括：

- 维护当前编辑目标节点，并在未显式选中节点时回退到场景根。
- 为每个编辑页面注入统一的编辑上下文。
- 在切换编辑目标、撤销重做、语言切换时同步各页状态。
- 将实时预览修改合并为一条可撤销命令，避免产生大量中间态。
- 对自动包裹的变换层进行撤销后目标回退，防止编辑孤立节点。

## 项目结构

节点编辑器相关代码集中在 `src/ui` 与 `src/ui/editor` 两个目录：

```mermaid
graph TB
dock["NodeEditorDock<br/>Dock 容器与编辑目标"] --> ctx["NodeEditorContext<br/>共享编辑上下文"]
dock --> transform["TransformPage<br/>位置/旋转/缩放"]
dock --> material["MaterialPage<br/>材质与渲染属性"]
dock --> texture["TexturePage<br/>纹理与 UV"]
dock --> mesh["MeshPage<br/>网格统计与几何操作"]
dock --> scene["SceneOptionsPage<br/>场景光照与背景"]
ctx --> view["OSGWidget<br/>3D 视图与场景级状态"]
ctx --> undo["QUndoStack<br/>撤销重做栈"]
```

**图表来源**   
- [NodeEditorDock.h:22-72](file://src/ui/NodeEditorDock.h#L22-L72)
- [NodeEditorDock.cpp:30-55](file://src/ui/NodeEditorDock.cpp#L30-L55)
- [NodeEditorContext.h:15-32](file://src/ui/editor/NodeEditorContext.h#L15-L32)

Dock 本身只负责 UI 骨架、编辑目标管理和页签重建；每个页面的控件创建、数据回填、用户输入处理都放在对应 `*Page` 文件中。这种分层让新增编辑页面不需要改动 Dock 的主流程。

**章节来源**   
- [NodeEditorDock.h:22-72](file://src/ui/NodeEditorDock.h#L22-L72)
- [NodeEditorDock.cpp:19-24](file://src/ui/NodeEditorDock.cpp#L19-L24)

## 核心组件

### NodeEditorDock

`NodeEditorDock` 继承自 `QDockWidget`，承担以下职责：

| 职责 | 说明 |
|---|---|
| 持有编辑上下文 | 构造时创建 `NodeEditorContext`，并把视图、撤销栈、有效节点查询、通知回调注入其中 |
| 管理当前节点 | 通过 `setNode` 设置显式编辑目标，未选中时由 `effectiveNode` 回退到场景根 |
| 构建页签 | `rebuildTabs` 创建五个编辑页面并加入滚动区域 |
| 同步状态 | `syncFromNode` 根据是否有显式目标启用或禁用节点级页签 |
| 撤销后校正 | `resyncNodeAfterUndo` 检测当前节点是否仍属于场景图，必要时回退到原始子节点 |
| 提交未决编辑 | `flushPendingEdits` 在切换节点前提交变换和材质的实时预览 |
| 更新目标标签 | `updateTargetLabel` 显示当前编辑对象名称与类型 |

Dock 还暴露 `nodeEdited` 信号，供主窗口刷新场景树和选中项。

**章节来源**   
- [NodeEditorDock.h:25-72](file://src/ui/NodeEditorDock.h#L25-L72)
- [NodeEditorDock.cpp:30-55](file://src/ui/NodeEditorDock.cpp#L30-L55)
- [NodeEditorDock.cpp:150-164](file://src/ui/NodeEditorDock.cpp#L150-L164)
- [NodeEditorDock.cpp:217-221](file://src/ui/NodeEditorDock.cpp#L217-L221)
- [NodeEditorDock.cpp:251-287](file://src/ui/NodeEditorDock.cpp#L251-L287)

### NodeEditorContext

`NodeEditorContext` 是一个轻量结构体，集中存放各编辑页面共享的运行时信息：

| 成员 | 用途 |
|---|---|
| `view` | 指向 `OSGWidget`，用于刷新视图和读取场景级渲染状态 |
| `undo` | 指向 `QUndoStack`，所有破坏性修改都应通过它入栈 |
| `effectiveNode` | 返回实际编辑目标：显式选中节点优先，否则返回场景根 |
| `hasTarget` | 判断是否存在显式节点目标 |
| `notifyEdited` | 通知外部刷新场景树与选中项 |
| `setCurrentNode` | 设置当前编辑目标，常用于自动包裹变换层后切换到包裹节点 |
| `setWrapUndoTarget` | 记录自动包裹前的原始节点，供撤销后回退 |
| `syncTransformPage` | 对齐等操作修改了变换后，把新值刷回变换页 |

这种设计避免了每个页面各自持有一份当前节点，从而减少撤销、重做、切换选中项时的状态错位。

**章节来源**   
- [NodeEditorContext.h:15-32](file://src/ui/editor/NodeEditorContext.h#L15-L32)
- [NodeEditorDock.cpp:33-43](file://src/ui/NodeEditorDock.cpp#L33-L43)

## 架构总览

节点编辑器采用“Dock 容器 + 共享上下文 + 独立页面”的分层架构。

```mermaid
classDiagram
class NodeEditorDock {
+setNode(node)
+getCurrentNode()
+syncFromNode()
+syncSceneOptions()
-setupUI()
-rebuildTabs()
-resyncNodeAfterUndo()
-flushPendingEdits()
-updateTargetLabel()
}
class NodeEditorContext {
+view
+undo
+effectiveNode()
+hasTarget()
+notifyEdited(node)
+setCurrentNode(node)
+setWrapUndoTarget(node)
+syncTransformPage()
}
class TransformPage {
+sync()
+flushPending()
-getEffectiveTransformNode()
-commitTransformEdit()
}
class MaterialPage {
+sync()
+flushPending()
-applyMaterialChanges()
-commitMaterialEdit()
}
class TexturePage {
+sync()
+invalidateAppliedCache()
-applyTextureScale()
-applyTextureWrapFilter()
}
class MeshPage {
+sync()
-applySimplify()
-recomputeNormals()
-centerModel()
-groundModel()
-flipNormals()
-mergeVertices()
}
class SceneOptionsPage {
+sync()
}
NodeEditorDock --> NodeEditorContext : "注入上下文"
NodeEditorDock --> TransformPage : "持有并同步"
NodeEditorDock --> MaterialPage : "持有并同步"
NodeEditorDock --> TexturePage : "持有并同步"
NodeEditorDock --> MeshPage : "持有并同步"
NodeEditorDock --> SceneOptionsPage : "持有并同步"
TransformPage --> NodeEditorContext : "读取上下文"
MaterialPage --> NodeEditorContext : "读取上下文"
TexturePage --> NodeEditorContext : "读取上下文"
MeshPage --> NodeEditorContext : "读取上下文"
SceneOptionsPage --> NodeEditorContext : "读取上下文"
```

**图表来源**   
- [NodeEditorDock.h:25-72](file://src/ui/NodeEditorDock.h#L25-L72)
- [NodeEditorContext.h:15-32](file://src/ui/editor/NodeEditorContext.h#L15-L32)
- [TransformPage.h:22-60](file://src/ui/editor/TransformPage.h#L22-L60)
- [MaterialPage.h:27-96](file://src/ui/editor/MaterialPage.h#L27-L96)
- [TexturePage.h:17-55](file://src/ui/editor/TexturePage.h#L17-L55)
- [MeshPage.h:15-51](file://src/ui/editor/MeshPage.h#L15-L51)
- [SceneOptionsPage.h:12-36](file://src/ui/editor/SceneOptionsPage.h#L12-L36)

## 详细组件分析

### 节点选择机制与属性同步

节点选择由 `NodeEditorDock::setNode` 驱动。当传入节点与当前节点相同时直接返回，避免撤销栈触发 `indexChanged` 时发生递归提交。切换前会先调用 `flushPendingEdits`，确保实时预览中的变换和材质修改不会丢失。

`syncFromNode` 决定哪些页签可用：

- 场景页始终可用。
- 变换、材质、纹理、网格页仅在存在显式节点目标时启用。
- 若当前处于节点级页签且没有目标，会自动切回场景页。

`syncSceneOptions` 则只刷新场景页，不重置节点级页签，适合快捷键修改渲染状态后的勾选回写。

```mermaid
sequenceDiagram
participant Main as "主窗口"
participant Dock as "NodeEditorDock"
participant Pages as "编辑页面"
participant Undo as "QUndoStack"
participant View as "OSGWidget"
Main->>Dock : setNode(目标节点)
Dock->>Dock : flushPendingEdits()
Dock->>Dock : m_currentNode = 目标节点
Dock->>Pages : syncFromNode()
Pages-->>Dock : 同步控件值
Note over Dock,View : 场景级页签始终可用
Note over Dock,Undo : 节点级页签需要显式目标
```

**图表来源**   
- [NodeEditorDock.cpp:150-164](file://src/ui/NodeEditorDock.cpp#L150-L164)
- [NodeEditorDock.cpp:251-287](file://src/ui/NodeEditorDock.cpp#L251-L287)

**章节来源**   
- [NodeEditorDock.cpp:150-164](file://src/ui/NodeEditorDock.cpp#L150-L164)
- [NodeEditorDock.cpp:251-287](file://src/ui/NodeEditorDock.cpp#L251-L287)

### TransformPage：变换编辑

变换页提供位置、旋转（航向/俯仰/偏航）、缩放和统一缩放开关。其关键行为如下：

- 支持 `MatrixTransform` 和 `PositionAttitudeTransform`。
- 若无有效变换节点，但节点不是场景根，会在提交时自动插入 `MatrixTransform` 包裹层。
- 用户拖动数值时立即就地修改场景图，实现实时预览，但不产生撤销记录。
- 300ms 防抖定时器把连续修改合并为一次提交。
- 提交时比较预览前快照，等价则恢复旧状态，避免空撤销条目。
- 自动包裹与变换应用被包装成宏命令，一次撤销即可还原包裹层和变换。

```mermaid
flowchart TD
Start(["用户修改位置/旋转/缩放"]) --> Preview["就地修改场景图<br/>不产生撤销记录"]
Preview --> Timer{"300ms 防抖超时"}
Timer --> |否| Preview
Timer --> |是| Commit["collectTransformValues()"]
Commit --> Compare{"与预览前快照等价?"}
Compare --> |是| Restore["恢复旧矩阵/分量"]
Compare --> |否| Apply["生成变换命令"]
Apply --> Wrap{"是否需要自动包裹?"}
Wrap --> |是| Macro["beginMacro / endMacro"]
Wrap --> |否| Push["push 到撤销栈"]
Macro --> Push
Push --> Update["更新 UI 并刷新视图"]
Restore --> Update
```

**图表来源**   
- [TransformPage.cpp:128-205](file://src/ui/editor/TransformPage.cpp#L128-L205)
- [TransformPage.cpp:387-418](file://src/ui/editor/TransformPage.cpp#L387-L418)
- [TransformPage.cpp:420-496](file://src/ui/editor/TransformPage.cpp#L420-L496)

**章节来源**   
- [TransformPage.h:22-60](file://src/ui/editor/TransformPage.h#L22-L60)
- [TransformPage.cpp:57-205](file://src/ui/editor/TransformPage.cpp#L57-L205)
- [TransformPage.cpp:247-336](file://src/ui/editor/TransformPage.cpp#L247-L336)
- [TransformPage.cpp:387-496](file://src/ui/editor/TransformPage.cpp#L387-L496)

### MaterialPage：材质编辑

材质页支持预设、颜色分量、透明度、混合模式、剔除面、着色模型、多边形模式和偏移等渲染属性。

重要实现细节包括：

- 使用 `MaterialPreviewWidget` 提供实时材质球预览。
- 预设下拉框会根据当前材质取值匹配预设名，而不是无条件回到“无”。
- 作用范围支持“仅此节点”和“整个子树”。
- 多节点共享同一 `StateSet` 时，先统计引用次数，再对目标写时复制，避免改一个牵连一片。
- 颜色选择器会复用实时预览状态机，立即提交离散操作。
- 提交时收集受影响节点的旧 `StateSet`，一次撤销完整还原。

```mermaid
sequenceDiagram
participant User as "用户"
participant Page as "MaterialPage"
participant SS as "osg : : StateSet"
participant Undo as "QUndoStack"
participant View as "OSGWidget"
User->>Page : 修改颜色/高光/透明度
Page->>Page : onMaterialControlChanged()
Page->>SS : 就地修改 StateSet
Page->>Page : 标记预览脏
Page->>Page : 300ms 防抖后 commitMaterialEdit()
Page->>Undo : push 材质命令
Page->>View : update()
```

**图表来源**   
- [MaterialPage.cpp:301-389](file://src/ui/editor/MaterialPage.cpp#L301-L389)
- [MaterialPage.cpp:391-590](file://src/ui/editor/MaterialPage.cpp#L391-L590)
- [MaterialPage.cpp:610-680](file://src/ui/editor/MaterialPage.cpp#L610-L680)

**章节来源**   
- [MaterialPage.h:27-96](file://src/ui/editor/MaterialPage.h#L27-L96)
- [MaterialPage.cpp:76-389](file://src/ui/editor/MaterialPage.cpp#L76-L389)
- [MaterialPage.cpp:391-590](file://src/ui/editor/MaterialPage.cpp#L391-L590)
- [MaterialPage.cpp:610-680](file://src/ui/editor/MaterialPage.cpp#L610-L680)

### TexturePage：纹理编辑

纹理页支持贴图启用、路径浏览、预览、环绕模式、过滤模式和 UV 缩放偏移。

UV 缩放直接改写 unit-0 的 `TexCoord` 数组，并通过几何体的 `UserDataContainer` 保存原始基准，使后续缩放始终以源 UV 为基准，避免漂移。若几何体没有 UV，系统会尝试借用其他纹理单元，或在无法找到 UV 时基于局部 XY 包围盒生成平面 UV。

```mermaid
flowchart TD
Input["用户输入 UV 缩放/偏移"] --> Validate{"值是否等于上次成功提交?"}
Validate --> |是| Noop["抑制重复命令"]
Validate --> |否| Walk["遍历目标子树中的 Geometry"]
Walk --> HasUV{"unit-0 有 UV?"}
HasUV --> |是| UseBase["读取 __OrigTexCoord0 基准"]
HasUV --> |否| TryOther["尝试其他纹理单元"]
TryOther --> |有| UseBase
TryOther --> |无| Generate["按局部 XY 包围盒生成平面 UV"]
UseBase --> Compute["计算新的 TexCoord0"]
Generate --> Compute
Compute --> Command["push UVTransformCommand"]
Command --> Cache["缓存已提交的 UV 值"]
Cache --> Notify["notifyEdited 刷新场景树"]
```

**图表来源**   
- [TexturePage.cpp:173-213](file://src/ui/editor/TexturePage.cpp#L173-L213)
- [TexturePage.cpp:245-492](file://src/ui/editor/TexturePage.cpp#L245-L492)
- [TexturePage.cpp:494-694](file://src/ui/editor/TexturePage.cpp#L494-L694)

**章节来源**   
- [TexturePage.h:17-55](file://src/ui/editor/TexturePage.h#L17-L55)
- [TexturePage.cpp:56-213](file://src/ui/editor/TexturePage.cpp#L56-L213)
- [TexturePage.cpp:245-492](file://src/ui/editor/TexturePage.cpp#L245-L492)
- [TexturePage.cpp:494-694](file://src/ui/editor/TexturePage.cpp#L494-L694)

### MeshPage：网格编辑

网格页提供网格统计、简化、法线重建、居中、落地、翻转法线和合并重合顶点等功能。

简化操作会先收集子树中的 `Geode`，深拷贝几何体后再执行简化；若启用法线重建，会先焊接重合顶点，再使用平滑法线访问器重建每顶点法线。居中与落地操作计算世界坐标包围盒，把平移量换算到父节点局部坐标系，必要时插入 `MatrixTransform` 包裹层。

```mermaid
flowchart TD
Start(["点击简化/法线/对齐/清理"]) --> Collect["遍历子树收集 Geode"]
Collect --> Empty{"是否存在几何体?"}
Empty --> |否| Warn["提示无几何体"]
Empty --> |是| Snapshot["保存原始几何体快照"]
Snapshot --> Modify["克隆几何体并执行操作"]
Modify --> Progress["显示进度对话框"]
Progress --> Command["push 撤销命令"]
Command --> Sync["更新统计与按钮可用状态"]
Sync --> Notify["notifyEdited 刷新场景树"]
```

**图表来源**   
- [MeshPage.cpp:56-105](file://src/ui/editor/MeshPage.cpp#L56-L105)
- [MeshPage.cpp:253-386](file://src/ui/editor/MeshPage.cpp#L253-L386)
- [MeshPage.cpp:435-537](file://src/ui/editor/MeshPage.cpp#L435-L537)
- [MeshPage.cpp:539-618](file://src/ui/editor/MeshPage.cpp#L539-L618)
- [MeshPage.cpp:624-710](file://src/ui/editor/MeshPage.cpp#L624-L710)

**章节来源**   
- [MeshPage.h:15-51](file://src/ui/editor/MeshPage.h#L15-L51)
- [MeshPage.cpp:253-386](file://src/ui/editor/MeshPage.cpp#L253-L386)
- [MeshPage.cpp:435-537](file://src/ui/editor/MeshPage.cpp#L435-L537)
- [MeshPage.cpp:539-618](file://src/ui/editor/MeshPage.cpp#L539-L618)
- [MeshPage.cpp:624-710](file://src/ui/editor/MeshPage.cpp#L624-L710)

### SceneOptionsPage：场景选项

场景选项页与节点无关，始终可用。它控制场景级光照开关、双面光照、环境光/漫反射/镜面光颜色、光源位置和背景色。这些修改直接写入 `OSGWidget`，不进入撤销栈。

`sync` 会从视图当前状态回填控件，因此键盘快捷键或其他入口修改渲染状态后，可通过 `NodeEditorDock::syncSceneOptions` 刷新勾选和颜色按钮。

**章节来源**   
- [SceneOptionsPage.h:12-36](file://src/ui/editor/SceneOptionsPage.h#L12-L36)
- [SceneOptionsPage.cpp:24-155](file://src/ui/editor/SceneOptionsPage.cpp#L24-L155)
- [SceneOptionsPage.cpp:157-195](file://src/ui/editor/SceneOptionsPage.cpp#L157-L195)
- [NodeEditorDock.cpp:283-286](file://src/ui/NodeEditorDock.cpp#L283-L286)

### 撤销重做系统集成

撤销重做系统贯穿所有破坏性编辑：

| 编辑类型 | 撤销策略 |
|---|---|
| 变换 | 捕获预览前矩阵或位置/姿态/缩放，等价时恢复旧值，自动包裹与变换合并为宏命令 |
| 材质 | 收集受影响节点的旧 `StateSet`，一次撤销还原整棵子树的材质相关属性 |
| 纹理 | UV 缩放为每个几何体保存 before/after 快照；环绕过滤单独记录纹理参数 |
| 网格 | 简化、法线重建、翻转法线以几何快照为单位入栈 |
| 场景选项 | 不进入撤销栈，直接写回视图 |

撤销后，Dock 会检查当前节点是否仍在场景图中。如果当前节点是被自动包裹的 `MatrixTransform` 且已被撤销移出场景，Dock 会回退到包裹前的原始子节点，并通知主窗口刷新选中项。

```mermaid
stateDiagram-v2
[*] --> 编辑中
编辑中 --> 实时预览 : valueChanged
实时预览 --> 已提交 : 防抖超时或 editingFinished
已提交 --> 编辑中 : 继续修改
编辑中 --> 切换节点 : setNode
切换节点 --> 已提交 : flushPendingEdits
已提交 --> 撤销 : QUndoStack : : indexChanged
撤销 --> 目标校验 : resyncNodeAfterUndo
目标校验 --> 编辑中 : 节点仍在场景中
目标校验 --> 回退目标 : 节点被移出场景
回退目标 --> 编辑中 : setNode(原始子节点)
回退目标 --> 无目标 : setNode(nullptr)
```

**图表来源**   
- [NodeEditorDock.cpp:47-55](file://src/ui/NodeEditorDock.cpp#L47-L55)
- [NodeEditorDock.cpp:166-215](file://src/ui/NodeEditorDock.cpp#L166-L215)
- [TransformPage.cpp:355-385](file://src/ui/editor/TransformPage.cpp#L355-L385)
- [TransformPage.cpp:420-496](file://src/ui/editor/TransformPage.cpp#L420-L496)
- [TexturePage.cpp:245-492](file://src/ui/editor/TexturePage.cpp#L245-L492)
- [MeshPage.cpp:435-537](file://src/ui/editor/MeshPage.cpp#L435-L537)

**章节来源**   
- [NodeEditorDock.cpp:47-55](file://src/ui/NodeEditorDock.cpp#L47-L55)
- [NodeEditorDock.cpp:166-215](file://src/ui/NodeEditorDock.cpp#L166-L215)

### 与 OSG 场景图的交互方式

节点编辑器通过以下方式与 OSG 场景图交互：

- **节点遍历**：使用 `osg::NodeVisitor` 遍历子树，例如材质共享统计、网格统计、UV 缩放、法线重建和简化。
- **属性获取**：从 `getStateSet` 读取材质、混合、深度、剔除面、着色模型、多边形模式等状态。
- **属性修改**：直接修改 `MatrixTransform`、`PositionAttitudeTransform`、`StateSet`、`Geometry` 的 `TexCoord` 和法线数组。
- **几何体克隆**：破坏性操作先深拷贝几何体，再在副本上修改，最后用命令替换原几何体。
- **用户数据缓存**：纹理 UV 缩放使用几何体的 `UserDataContainer` 保存原始基准，避免多次编辑累积误差。
- **包围盒计算**：网格对齐使用 `ComputeBoundsVisitor` 计算世界坐标包围盒。

**章节来源**   
- [MaterialPage.cpp:735-758](file://src/ui/editor/MaterialPage.cpp#L735-L758)
- [TexturePage.cpp:272-436](file://src/ui/editor/TexturePage.cpp#L272-L436)
- [MeshPage.cpp:56-90](file://src/ui/editor/MeshPage.cpp#L56-L90)
- [MeshPage.cpp:209-247](file://src/ui/editor/MeshPage.cpp#L209-L247)

## 依赖关系分析

```mermaid
graph LR
NodeEditorDock --> NodeEditorContext
NodeEditorDock --> TransformPage
NodeEditorDock --> MaterialPage
NodeEditorDock --> TexturePage
NodeEditorDock --> MeshPage
NodeEditorDock --> SceneOptionsPage
TransformPage --> EditCommand
MaterialPage --> EditCommand
TexturePage --> EditCommand
MeshPage --> EditCommand
TransformPage --> OSGWidget
MaterialPage --> OSGWidget
TexturePage --> OSGWidget
MeshPage --> OSGWidget
SceneOptionsPage --> OSGWidget
```

**图表来源**   
- [NodeEditorDock.cpp:1-18](file://src/ui/NodeEditorDock.cpp#L1-L18)
- [TransformPage.cpp:1-5](file://src/ui/editor/TransformPage.cpp#L1-L5)
- [MaterialPage.cpp:1-5](file://src/ui/editor/MaterialPage.cpp#L1-L5)
- [TexturePage.cpp:1-5](file://src/ui/editor/TexturePage.cpp#L1-L5)
- [MeshPage.cpp:1-5](file://src/ui/editor/MeshPage.cpp#L1-L5)
- [SceneOptionsPage.cpp:1-4](file://src/ui/editor/SceneOptionsPage.cpp#L1-L4)

Dock 与编辑页面之间是松耦合关系：页面通过 `NodeEditorContext` 获取编辑目标、撤销栈和刷新回调，不直接依赖主窗口。这样新增页面只需实现 `sync`、`flushPending` 等方法，并由 Dock 注册到页签。

**章节来源**   
- [NodeEditorDock.cpp:19-24](file://src/ui/NodeEditorDock.cpp#L19-L24)
- [NodeEditorContext.h:15-32](file://src/ui/editor/NodeEditorContext.h#L15-L32)

## 性能与交互特性

节点编辑器在性能和用户体验方面做了多项优化：

| 优化点 | 效果 |
|---|---|
| 实时预览 + 防抖 | 用户频繁拖动数值时不会产生大量撤销条目 |
| no-op 抑制 | 值未变化时不生成空命令 |
| 撤销前快照 | 一次撤销还原整棵子树的状态 |
| 写时复制材质 | 多节点共享 `StateSet` 时避免误改其他节点 |
| 滚动区域包裹页面 | 避免 Dock 最小高度被大页面撑出屏幕 |
| 网格操作进度对话框 | 长时间操作有可见反馈 |
| 隐藏子树也参与编辑 | UV 缩放和纹理操作不受节点掩码影响 |
| 语言切换重建页签 | 避免逐条替换文本导致的内存残留 |

**章节来源**   
- [NodeEditorDock.cpp:57-67](file://src/ui/NodeEditorDock.cpp#L57-L67)
- [NodeEditorDock.cpp:91-124](file://src/ui/NodeEditorDock.cpp#L91-L124)
- [TransformPage.cpp:128-205](file://src/ui/editor/TransformPage.cpp#L128-L205)
- [MaterialPage.cpp:735-758](file://src/ui/editor/MaterialPage.cpp#L735-L758)
- [TexturePage.cpp:257-264](file://src/ui/editor/TexturePage.cpp#L257-L264)
- [MeshPage.cpp:92-105](file://src/ui/editor/MeshPage.cpp#L92-L105)

## 故障排查指南

| 现象 | 可能原因 | 排查建议 |
|---|---|---|
| 变换页不可用 | 未显式选中节点 | 在场景树或 3D 视图中选中节点 |
| 变换页显示不支持 | 当前目标是场景根 | 场景根无法包裹，需选中子节点 |
| 撤销后编辑目标消失 | 自动包裹的 `MatrixTransform` 被撤销移出场景 | 检查 `resyncNodeAfterUndo` 是否回退到原始子节点 |
| 材质修改牵连其他节点 | 多个节点共享同一 `StateSet` | 确认作用范围和写时复制逻辑 |
| UV 缩放无效 | 几何体没有 UV 且无法生成平面 UV | 查看 UV 提示标签，确认扫描到的几何体数量 |
| 纹理预览为空 | 纹理图像不存在或格式不支持 | 检查纹理路径和图像数据 |
| 网格操作无响应 | 选中节点不含几何体 | 查看统计标签和按钮可用状态 |
| 场景选项未刷新 | 外部修改了光照或背景 | 调用 `syncSceneOptions` |

**章节来源**   
- [NodeEditorDock.cpp:166-215](file://src/ui/NodeEditorDock.cpp#L166-L215)
- [TransformPage.cpp:247-279](file://src/ui/editor/TransformPage.cpp#L247-L279)
- [TexturePage.cpp:446-492](file://src/ui/editor/TexturePage.cpp#L446-L492)
- [MeshPage.cpp:388-417](file://src/ui/editor/MeshPage.cpp#L388-L417)
- [SceneOptionsPage.cpp:157-195](file://src/ui/editor/SceneOptionsPage.cpp#L157-L195)

## 结论

节点编辑器 Dock 通过清晰的职责划分实现了可扩展的模型属性编辑体验。Dock 负责编辑目标和页签生命周期，`NodeEditorContext` 提供共享上下文，五个编辑页面分别处理变换、材质、纹理、网格和场景选项。

其核心优势在于：

- 编辑目标单点管理，避免页间状态错位。
- 实时预览与撤销重做分离，兼顾流畅性和安全性。
- 对共享 `StateSet`、共享 UV 基准、共享几何体等边界情况做了专门处理。
- 自动包裹变换层在撤销后能正确回退编辑目标。
- 场景选项独立于节点，始终可用且不影响节点级编辑门控。

## 附录：自定义编辑页面开发指南

若要新增一个编辑页面，建议遵循以下实践：

1. **创建页面类**  
   继承 `QWidget`，构造函数接收 `NodeEditorContext*`。

2. **实现必要接口**  
   - `sync()`：从当前编辑目标回填控件值。
   - `flushPending()`：在切换节点前提交未决的实时预览。
   - 若页面只做一次性破坏性操作，可不实现 `flushPending`，由 Dock 默认忽略。

3. **通过上下文访问编辑目标**  
   使用 `m_ctx->effectiveNode()` 获取实际编辑目标，不要自行维护当前节点。

4. **使用撤销栈**  
   任何会改变场景图的操作都应通过 `m_ctx->undo->push(...)` 入栈。

5. **通知外部刷新**  
   修改完成后调用 `m_ctx->notifyEdited(node)`，让主窗口刷新场景树和选中项。

6. **避免创建不必要的 OSG 对象**  
   只读 UI 同步时不要调用 `getOrCreateStateSet`，应使用 `getStateSet`。

7. **处理共享资源**  
   若可能修改共享 `StateSet`、共享 UV 数组或共享几何体，应先统计引用或保存快照。

8. **保持 UI 同步安全**  
   使用类似 `m_updatingXxx` 的标志位，防止控件变更再次触发自身回调。

9. **考虑撤销后状态失效**  
   若撤销会还原底层数据，应在 `NodeEditorDock::resyncNodeAfterUndo` 中失效相关缓存，例如纹理页的 `invalidateAppliedCache`。

10. **注册到 Dock**  
    在 `rebuildTabs` 中创建页面实例并加入 `QTabWidget`，同时更新成员指针顺序，因为 `syncFromNode` 依赖索引顺序。

**章节来源**   
- [NodeEditorDock.cpp:91-124](file://src/ui/NodeEditorDock.cpp#L91-L124)
- [NodeEditorDock.cpp:251-287](file://src/ui/NodeEditorDock.cpp#L251-L287)
- [NodeEditorContext.h:15-32](file://src/ui/editor/NodeEditorContext.h#L15-L32)
- [TexturePage.cpp:24-26](file://src/ui/editor/TexturePage.h#L24-L26)
- [MaterialPage.cpp:391-425](file://src/ui/editor/MaterialPage.cpp#L391-L425)