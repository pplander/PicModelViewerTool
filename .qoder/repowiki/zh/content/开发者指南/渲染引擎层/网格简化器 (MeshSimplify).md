# 网格简化器 (MeshSimplify)

<cite>
**本文引用的文件**
- [src/render/MeshSimplify.h](file://src/render/MeshSimplify.h)
- [src/render/MeshSimplify.cpp](file://src/render/MeshSimplify.cpp)
- [src/ui/editor/MeshPage.cpp](file://src/ui/editor/MeshPage.cpp)
- [tests/tst_meshops.cpp](file://tests/tst_meshops.cpp)
- [tests/tst_meshdiag.cpp](file://tests/tst_meshdiag.cpp)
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

`MeshSimplify` 是本项目中负责三维网格几何处理的核心工具模块，位于渲染层。它从界面编辑逻辑中独立出来，提供可被单元测试直接覆盖的纯几何算法能力，避免构造 Qt 控件即可验证焊接、简化与法线重建等关键行为。

该模块主要解决三类问题：

- **顶点焊接**：按量化后的位置合并重合顶点，并同步压缩所有每顶点属性数组，保证索引、顶点、法线、颜色、UV 通道和顶点属性长度严格一致。
- **边折叠简化**：基于 OpenSceneGraph 的简化器进行三角形数量缩减，同时加入最大误差比例与包围盒尺寸保护，防止小网格被塌成几个点或面片错乱。
- **法线重建**：按折痕角重建每顶点法线，硬边处通过复制顶点保持锐利边缘。

这些能力由 `MeshPage` 在"简化""重新计算法线""合并顶点"等操作中调用，并通过测试用例持续回归。

**更新** 最近修复了法线重建逻辑的关键问题：当顶点被焊接到相同位置时，即使禁用重建法线选项也必须重新构建法线，避免着色伪影。同时更新了默认折痕角从π(180°)改为约60°(1.0471975511965976弧度)，以更好地保留硬边同时保持平滑表面。

## 项目结构

`MeshSimplify` 以头文件和实现文件的形式组织在渲染子目录中，对外暴露一个命名空间接口；UI 编辑页面对其进行封装调用；测试代码则直接对命名空间中的函数进行断言。

```mermaid
graph TB
UI["界面编辑页<br/>MeshPage"] --> API["MeshSimplify 命名空间接口"]
API --> Weld["顶点焊接<br/>weldGeometryVertices"]
API --> Simplify["边折叠简化<br/>simplifyGeometry"]
API --> Normals["法线重建<br/>rebuildNormals"]
API --> Count["三角形统计<br/>countTriangles"]
Impl["MeshSimplify 实现<br/>内部辅助函数"] --> Weld
Impl --> Simplify
Impl --> Normals
Impl --> Count
Tests["单元测试<br/>tst_meshops / tst_meshdiag"] --> API
```

**图表来源**
- [src/render/MeshSimplify.h:9-62](file://src/render/MeshSimplify.h#L9-L62)
- [src/render/MeshSimplify.cpp:16-258](file://src/render/MeshSimplify.cpp#L16-L258)
- [src/render/MeshSimplify.cpp:260-447](file://src/render/MeshSimplify.cpp#L260-L447)
- [src/ui/editor/MeshPage.cpp:386-417](file://src/ui/editor/MeshPage.cpp#L386-L417)
- [src/ui/editor/MeshPage.cpp:462-470](file://src/ui/editor/MeshPage.cpp#L462-L470)
- [src/ui/editor/MeshPage.cpp:728-740](file://src/ui/editor/MeshPage.cpp#L728-L740)
- [tests/tst_meshops.cpp:303-433](file://tests/tst_meshops.cpp#L303-L433)
- [tests/tst_meshdiag.cpp:431-449](file://tests/tst_meshdiag.cpp#L431-L449)

**章节来源**
- [src/render/MeshSimplify.h:1-65](file://src/render/MeshSimplify.h#L1-L65)
- [src/render/MeshSimplify.cpp:1-452](file://src/render/MeshSimplify.cpp#L1-L452)
- [src/ui/editor/MeshPage.cpp:350-418](file://src/ui/editor/MeshPage.cpp#L350-L418)
- [src/ui/editor/MeshPage.cpp:420-495](file://src/ui/editor/MeshPage.cpp#L420-L495)
- [src/ui/editor/MeshPage.cpp:700-764](file://src/ui/editor/MeshPage.cpp#L700-L764)
- [tests/tst_meshops.cpp:290-438](file://tests/tst_meshops.cpp#L290-L438)
- [tests/tst_meshdiag.cpp:250-449](file://tests/tst_meshdiag.cpp#L250-L449)

## 核心组件

`MeshSimplify` 命名空间对外暴露以下核心能力：

| 组件 | 作用 | 关键输入 | 关键输出 |
|---|---|---|---|
| `weldGeometryVertices` | 按量化位置合并重合顶点，统一重排所有每顶点属性 | `osg::Geometry`、可选 epsilon | `WeldResult`，包含是否支持、是否发生焊接、前后顶点数 |
| `simplifyGeometry` | 就地简化三角形网格，带塌陷保护 | `osg::Geometry`、`SimplifyOptions` | `SimplifyOutcome`，包含是否应用、是否回滚、前后顶点与三角形数量 |
| `rebuildNormals` | 按折痕角重建每顶点法线 | `osg::Geometry`、折痕角弧度 | 原地修改法线数组 |
| `countTriangles` | 统计三角形数量 | `osg::Geometry` | 三角形数量 |

其中 `SimplifyOptions` 控制目标三角形比例、折痕角、是否重建法线、最大相对误差比例以及最小包围盒比例；`WeldResult` 与 `SimplifyOutcome` 用于向调用方报告操作是否安全、是否真正生效。

**更新** `SimplifyOptions` 中的默认折痕角已从 π(180°) 更新为约 60°(1.0471975511965976弧度)，以更好地保留硬边同时保持平滑表面。

**章节来源**
- [src/render/MeshSimplify.h:12-62](file://src/render/MeshSimplify.h#L12-L62)

## 架构总览

下图展示 `MeshSimplify` 在系统中的整体交互方式：UI 编辑页面对选中节点下的每个 `Geode` 和 `Drawable` 做深拷贝，再交给 `MeshSimplify` 处理；若结果不可信，则保留原始 drawable。

```mermaid
sequenceDiagram
participant UI as "MeshPage"
participant Geode as "osg : : Geode"
participant Drawable as "osg : : Drawable"
participant Geometry as "osg : : Geometry"
participant Mesh as "MeshSimplify"
participant OSGUtil as "OpenSceneGraph 工具"
UI->>Geode : 遍历子节点与可绘制对象
Geode-->>UI : 返回 Drawable 列表
UI->>Drawable : 判断是否为 Geometry
Drawable-->>UI : 返回 Geometry 引用
UI->>Geometry : 深拷贝为克隆几何
UI->>Mesh : 调用 simplifyGeometry 或 weldGeometryVertices
Mesh->>OSGUtil : 使用 Simplifier / SmoothingVisitor
OSGUtil-->>Mesh : 返回简化或法线结果
Mesh-->>UI : 返回 WeldResult 或 SimplifyOutcome
UI->>UI : 根据 applied / supported / rolledBack 决定是否替换
UI->>UI : 提交撤销命令并请求渲染
```

**图表来源**
- [src/ui/editor/MeshPage.cpp:364-417](file://src/ui/editor/MeshPage.cpp#L364-L417)
- [src/ui/editor/MeshPage.cpp:445-488](file://src/ui/editor/MeshPage.cpp#L445-L488)
- [src/ui/editor/MeshPage.cpp:704-757](file://src/ui/editor/MeshPage.cpp#L704-L757)
- [src/render/MeshSimplify.cpp:383-449](file://src/render/MeshSimplify.cpp#L383-L449)

## 详细组件分析

### 顶点焊接组件

顶点焊接是后续简化与法线重建的基础。旧实现只重排第一个 UV 通道，导致其他 UV 通道、法线和颜色数组长度不一致，最终贴图与颜色错位。新实现收集全部每顶点属性数组，并在发生实际焊接时使用统一的映射表原地压缩，确保所有数组长度与顶点数一致。

```mermaid
flowchart TD
Start["进入 weldGeometryVertices"] --> CheckVertex["检查顶点数组是否存在且非空"]
CheckVertex --> OnlyTriangle{"是否仅含三角形图元?"}
OnlyTriangle --> |否| ReturnUnsupported["返回不支持，不修改几何"]
OnlyTriangle --> |是| ComputeEpsilon["计算或默认 epsilon"]
ComputeEpsilon --> CollectArrays["收集所有每顶点属性数组"]
CollectArrays --> ArraysValid{"属性数组尺寸与类型有效?"}
ArraysValid --> |否| ReturnUnsupported
ArraysValid --> |是| BuildMap["构建量化位置到新下标映射"]
BuildMap --> RemapIndices["展平并重写索引缓冲"]
RemapIndices --> CompactArrays["按同一映射压缩顶点与属性数组"]
CompactArrays --> Invalidate["标记显示列表与包围盒失效"]
Invalidate --> ReturnResult["返回 WeldResult"]
```

**图表来源**
- [src/render/MeshSimplify.cpp:271-366](file://src/render/MeshSimplify.cpp#L271-L366)

关键点包括：

- 非三角形图元会被视为不支持，避免线段或点集被错误转换。
- 当 epsilon 小于等于 0 时，按包围盒对角线的固定比例自动选择容差。
- 所有 UV 通道、法线、颜色、雾坐标和顶点属性都会被收集并按相同映射压缩。
- 索引缓冲被展平为普通三角形索引，避免 strip/fan 分段展开错误。
- 若未发生实际焊接，仍会清理无效状态，但不会改变顶点数量。

**章节来源**
- [src/render/MeshSimplify.cpp:19-32](file://src/render/MeshSimplify.cpp#L19-L32)
- [src/render/MeshSimplify.cpp:34-91](file://src/render/MeshSimplify.cpp#L34-L91)
- [src/render/MeshSimplify.cpp:112-189](file://src/render/MeshSimplify.cpp#L112-L189)
- [src/render/MeshSimplify.cpp:253-258](file://src/render/MeshSimplify.cpp#L253-L258)
- [src/render/MeshSimplify.cpp:271-366](file://src/render/MeshSimplify.cpp#L271-L366)
- [tests/tst_meshops.cpp:303-327](file://tests/tst_meshops.cpp#L303-L327)

### 简化组件

简化流程先检查几何有效性，再执行顶点焊接，然后调用 OpenSceneGraph 的简化器进行边折叠，最后进行法线重建与塌陷保护。

```mermaid
flowchart TD
Start["进入 simplifyGeometry"] --> CheckEmpty{"顶点数组为空?"}
CheckEmpty --> |是| ReturnNotSupported["返回不支持"]
CheckEmpty --> CheckTriangle{"是否仅含三角形图元?"}
CheckTriangle --> |否| ReturnNotSupported
CheckTriangle --> RecordBefore["记录前后顶点与三角形数量"]
RecordBefore --> RatioCheck{"目标比例接近 1 或三角太少?"}
RatioCheck --> |是| ReturnEarly["提前返回，不做简化"]
RatioCheck --> |否| Weld["执行顶点焊接"]
Weld --> WeldSupported{"焊接是否支持?"}
WeldSupported --> |否| ReturnNotSupported
WeldSupported --> ConfigureSimplifier["配置 Simplifier"]
ConfigureSimplifier --> ApplySimplifier["接受简化器"]
ApplySimplifier --> RebuildNormals{"是否需要重建法线?"}
RebuildNormals --> |是| DoRebuild["按折痕角重建法线"]
RebuildNormals --> |否| CheckCollapse["检查是否塌陷"]
DoRebuild --> CheckCollapse
CheckCollapse --> Collapsed{"三角数为 0 / 顶点不足 / 包围盒明显缩小?"}
Collapsed --> |是| Rollback["标记回滚，不应用"]
Collapsed --> |否| Apply["标记已应用"]
Apply --> End["返回 SimplifyOutcome"]
Rollback --> End
ReturnNotSupported --> End
ReturnEarly --> End
```

**图表来源**
- [src/render/MeshSimplify.cpp:383-449](file://src/render/MeshSimplify.cpp#L383-L449)

简化器的关键设计包括：

- 关闭内置平滑，使法线统一由 `rebuildNormals` 按折痕角重建。
- 关闭三角带输出，保持普通三角形索引网格。
- 使用相对包围盒对角线的最大误差比例限制单次折叠误差，避免小网格塌成少数点。
- 简化后检查三角数、顶点数和包围盒对角线比例，任一条件触发即回滚。
- 调用方必须丢弃 `applied == false` 的结果，否则几何内容不可信。

**更新** 法线重建逻辑已修复：当顶点被焊接到相同位置时（`weld.welded` 为真），即使用户禁用了重建法线选项（`options.rebuildNormals == false`），也必须重新构建法线，以避免着色伪影。这是因为焊接按位置合并顶点，重合点上原本不同的法线只能保留一条，如果不重建会导致阴影成片发脏。

**章节来源**
- [src/render/MeshSimplify.cpp:383-449](file://src/render/MeshSimplify.cpp#L383-L449)
- [tests/tst_meshops.cpp:360-416](file://tests/tst_meshops.cpp#L360-L416)
- [tests/tst_meshdiag.cpp:436-449](file://tests/tst_meshdiag.cpp#L436-L449)

### 法线重建组件

法线重建通过临时 `Geode` 包装几何，并使用 `SmoothingVisitor` 按折痕角计算法线。折痕角较大时，立方体等硬边模型能保持较少顶点；折痕角较小时，硬边会被拆分为更多顶点，从而形成锐利边缘。

```mermaid
flowchart TD
Start["进入 rebuildNormals"] --> ClearNormal["清空原法线数组"]
ClearNormal --> WrapGeode["将几何放入临时 Geode"]
WrapGeode --> CreateVisitor["创建 SmoothingVisitor"]
CreateVisitor --> SetCrease["设置折痕角"]
SetCrease --> AcceptVisitor["接受访问器"]
AcceptVisitor --> RemoveDrawable["移除临时可绘制对象"]
RemoveDrawable --> Invalidate["标记几何失效"]
Invalidate --> End["完成法线重建"]
```

**图表来源**
- [src/render/MeshSimplify.cpp:368-381](file://src/render/MeshSimplify.cpp#L368-L381)
- [tests/tst_meshops.cpp:418-433](file://tests/tst_meshops.cpp#L418-433)

**更新** 默认折痕角已从 π(180°) 更新为约 60°(1.0471975511965976弧度)。取 PI 等于全平滑：同位置但分属不同面的顶点会被合成一条平均法线，90° 硬边被抹平、阴影成片发脏，因此默认 60° 能更好地保留硬边同时保持平滑表面。

**章节来源**
- [src/render/MeshSimplify.cpp:368-381](file://src/render/MeshSimplify.cpp#L368-L381)
- [tests/tst_meshops.cpp:418-433](file://tests/tst_meshops.cpp#L418-433)

### 三角形统计组件

`countTriangles` 复用内部遍历逻辑，对 `TRIANGLES`、`TRIANGLE_STRIP` 和 `TRIANGLE_FAN` 三种图元模式分别计数，可用于调试、诊断和测试断言。

**章节来源**
- [src/render/MeshSimplify.cpp:264-269](file://src/render/MeshSimplify.cpp#L264-L269)
- [tests/tst_meshdiag.cpp:257-259](file://tests/tst_meshdiag.cpp#L257-L259)

### DrawArrayLengths 分段遍历修复

OpenSceneGraph 的 `DrawArrayLengths` 原始集中，每个 length 是一段独立的 strip 或 fan；绘制时逐段调用 `glDrawArrays`，因此索引只是相对于当前段的偏移。如果跨段连成一条序列，strip 或 fan 的奇偶翻转与公共顶点规则会被破坏，从而生成原模型不存在的三角形，这也是简化后模型表面出现乱面的重要原因之一。

为此，实现新增匿名命名空间内的 `forEachTriangle` 模板函数，把顶点索引三元组以回调形式暴露给调用方，并对 `DrawArrayLengths` 按 length 分段展开：

- 对 `TRIANGLES`，按步长 3 读取三个索引。
- 对 `TRIANGLE_STRIP`，按顺序读取连续三个索引，并根据段内下标的奇偶性交换前两个顶点，保持原绕序。
- 对 `TRIANGLE_FAN`，以段首顶点作为枢纽，依次连接相邻两个顶点。
- 对 `DrawArrayLengths`，维护 `base` 偏移量，逐段调用内部 `emitRange`；对其它 `PrimitiveSet`，直接使用整个索引范围。
- `countTriangles`、`weldGeometryVertices` 和 `simplifyGeometry` 都通过该函数遍历三角形，不再手工区分 strip/fan 或误用全局索引。

```mermaid
flowchart TD
Start["forEachTriangle(geom, fn)"] --> LoopSets["遍历 PrimitiveSet"]
LoopSets --> CheckType{"是否为 DrawArrayLengths?"}
CheckType --> |是| InitBase["初始化 base = 0"]
InitBase --> LoopLen["遍历每个 length"]
LoopLen --> EmitSeg["按 mode 分段 emitRange(base, len)"]
EmitSeg --> AdvanceBase["base += len"]
AdvanceBase --> MoreLen{"还有 length?"}
MoreLen --> |是| LoopLen
MoreLen --> |否| NextSet["下一个 PrimitiveSet"]
CheckType --> |否| EmitAll["emitRange(0, numIndices)"]
EmitAll --> NextSet
NextSet --> Done["结束"]
```

**图表来源**
- [src/render/MeshSimplify.cpp:34-92](file://src/render/MeshSimplify.cpp#L34-L92)

这一改动带来的影响包括：

- 三角形统计不再因 strip/fan 分段而漏算或重复。
- 顶点焊接在重建索引缓冲时，能够正确把 strip/fan 展平为普通三角形索引，避免跨段产生非法三角形。
- 简化流程在统计前后三角形数量、写入简化后索引时，都能得到与绘制语义一致的三角形集合。
- 测试中针对 strip 分段的断言可以稳定验证各段保持独立，不会被错误拼接。

**章节来源**
- [src/render/MeshSimplify.cpp:34-92](file://src/render/MeshSimplify.cpp#L34-L92)
- [src/render/MeshSimplify.cpp:264-269](file://src/render/MeshSimplify.cpp#L264-L269)
- [src/render/MeshSimplify.cpp:343-352](file://src/render/MeshSimplify.cpp#L343-L352)
- [src/render/MeshSimplify.cpp:399-400](file://src/render/MeshSimplify.cpp#L399-L400)
- [src/render/MeshSimplify.cpp:424-425](file://src/render/MeshSimplify.cpp#L424-L425)
- [tests/tst_meshdiag.cpp:411-449](file://tests/tst_meshdiag.cpp#L411-L449)

### UI 集成分析

`MeshPage` 是 `MeshSimplify` 的主要使用者。它在"简化"操作中先深拷贝几何，再调用 `simplifyGeometry`；在"重新计算法线"和"合并顶点"操作中分别调用 `weldGeometryVertices` 与 `rebuildNormals`。所有操作都通过快照保存原始 drawable，以便撤销；若结果不支持或未应用，则保留原始 drawable。

```mermaid
sequenceDiagram
participant User as "用户"
participant Page as "MeshPage"
participant Model as "场景节点"
participant Clone as "克隆几何"
participant Mesh as "MeshSimplify"
User->>Page : 点击简化 / 重新计算法线 / 合并顶点
Page->>Model : 收集 Geode 与 Drawable
Page->>Clone : 深拷贝 Geometry
Page->>Mesh : 调用焊接 / 简化 / 法线重建
Mesh-->>Page : 返回结果结构
Page->>Page : 判断 supported / applied / rolledBack
Page->>Page : 提交撤销命令并更新 UI
Page->>User : 提示处理结果
```

**图表来源**
- [src/ui/editor/MeshPage.cpp:364-417](file://src/ui/editor/MeshPage.cpp#L364-L417)
- [src/ui/editor/MeshPage.cpp:445-488](file://src/ui/editor/MeshPage.cpp#L445-L488)
- [src/ui/editor/MeshPage.cpp:704-757](file://src/ui/editor/MeshPage.cpp#L704-L757)

**章节来源**
- [src/ui/editor/MeshPage.cpp:350-418](file://src/ui/editor/MeshPage.cpp#L350-L418)
- [src/ui/editor/MeshPage.cpp:420-495](file://src/ui/editor/MeshPage.cpp#L420-L495)
- [src/ui/editor/MeshPage.cpp:700-764](file://src/ui/editor/MeshPage.cpp#L700-L764)

### 测试覆盖分析

测试用例覆盖了多个历史缺陷和边界情况：

- 验证所有每顶点属性数组都被压缩，而不仅是第一个 UV 通道。
- 验证非三角形几何不被修改。
- 验证立方体简化后形状没有塌陷，且顶点与三角形数量满足预期。
- 验证球体简化后三角形比例落在合理区间。
- 验证折痕角影响法线重建结果。
- 验证 `DrawArrayLengths` 各段 strip 保持独立，不能跨段连成一条。

**更新** 新增了针对法线重建逻辑修复的测试用例 `weldThenRebuildKeepsHardEdgeNormals`，验证即使关掉"重建法线"选项，焊接过的网格也必须重建法线，确保硬边处的法线正确。

```mermaid
flowchart TD
TestStart["测试入口"] --> WeldTest["焊接测试"]
WeldTest --> NonTriangleTest["非三角形测试"]
NonTriangleTest --> CubeTest["立方体简化测试"]
CubeTest --> SphereTest["球体简化测试"]
SphereTest --> CreaseTest["折痕角测试"]
CreaseTest --> StripTest["Strip 分段测试"]
StripTest --> HardEdgeTest["硬边法线测试"]
HardEdgeTest --> TestEnd["测试结束"]
```

**图表来源**
- [tests/tst_meshops.cpp:294-433](file://tests/tst_meshops.cpp#L294-L433)
- [tests/tst_meshops.cpp:488-519](file://tests/tst_meshops.cpp#L488-L519)

**章节来源**
- [tests/tst_meshops.cpp:290-438](file://tests/tst_meshops.cpp#L290-L438)
- [tests/tst_meshops.cpp:488-519](file://tests/tst_meshops.cpp#L488-L519)
- [tests/tst_meshdiag.cpp:411-449](file://tests/tst_meshdiag.cpp#L411-L449)

## 依赖关系分析

`MeshSimplify` 依赖 OpenSceneGraph 的几何、数组、图元和工具类，并通过命名空间对外暴露稳定接口。UI 层通过 `MeshPage` 间接依赖该模块；测试层直接依赖命名空间接口。

```mermaid
graph LR
Header["MeshSimplify.h"] --> Impl["MeshSimplify.cpp"]
Impl --> OSGArray["osg::Array"]
Impl --> OSGGeom["osg::Geometry"]
Impl --> OSGPrim["osg::PrimitiveSet"]
Impl --> OSGUtilSimp["osgUtil::Simplifier"]
Impl --> OSGUtilSmooth["osgUtil::SmoothingVisitor"]
UI["MeshPage.cpp"] --> Header
Tests["tst_meshops.cpp / tst_meshdiag.cpp"] --> Header
```

**图表来源**
- [src/render/MeshSimplify.h:1-65](file://src/render/MeshSimplify.h#L1-L65)
- [src/render/MeshSimplify.cpp:1-14](file://src/render/MeshSimplify.cpp#L1-L14)
- [src/ui/editor/MeshPage.cpp:386-396](file://src/ui/editor/MeshPage.cpp#L386-L396)
- [tests/tst_meshops.cpp:303-327](file://tests/tst_meshops.cpp#L303-L327)
- [tests/tst_meshdiag.cpp:431-449](file://tests/tst_meshdiag.cpp#L431-L449)

耦合特点如下：

- 对外接口集中在命名空间中，降低 UI 层与具体实现的耦合。
- 内部辅助函数放在匿名命名空间，避免污染外部可见符号。
- 对 OpenSceneGraph 的依赖集中在实现文件中，头文件仅声明必要类型。
- UI 层通过快照机制隔离原始几何，避免误改共享 drawable。
- 测试直接依赖命名空间接口，便于无 GUI 环境运行。

**章节来源**
- [src/render/MeshSimplify.h:1-65](file://src/render/MeshSimplify.h#L1-L65)
- [src/render/MeshSimplify.cpp:16-258](file://src/render/MeshSimplify.cpp#L16-L258)
- [src/ui/editor/MeshPage.cpp:378-401](file://src/ui/editor/MeshPage.cpp#L378-L401)
- [tests/tst_meshops.cpp:303-327](file://tests/tst_meshops.cpp#L303-L327)

## 性能考量

网格简化与法线重建的成本随顶点数、三角形数和属性数组数量增长。当前实现的关键性能特征包括：

- 顶点焊接使用量化键值建立映射，时间复杂度大致与顶点数线性相关，但哈希或树形结构的常数因子会影响大网格表现。
- 三角形遍历通过 `forEachTriangle` 统一处理 `TRIANGLES`、`TRIANGLE_STRIP` 和 `TRIANGLE_FAN`，并对 `DrawArrayLengths` 分段迭代，避免跨段生成错误三角形。
- 属性数组压缩使用访问器模式，对支持的数组类型批量处理，不支持的类型会直接标记为不支持，避免部分压缩导致长度不一致。
- 简化器关闭内置平滑和三角带输出，减少额外数据结构变化。
- 包围盒对角线用于归一化误差和塌陷判定，避免绝对尺度对小网格造成过度简化。
- UI 层对每个 Geode 显示进度条，避免长时间阻塞主线程。

**更新** 由于修复了法线重建逻辑，当顶点被焊接时必须重新构建法线，这可能会增加一些额外的计算开销，但这是必要的，以确保着色质量。新的默认 60° 折痕角相比原来的 180° 会产生更多的顶点分割，但也提供了更好的硬边保留效果。

优化建议：

- 对超大网格可考虑分块简化或按需简化。
- 对属性数组较多且尺寸一致的几何，可缓存压缩映射以减少重复计算。
- 对频繁调用的法线重建，可在 UI 层增加开关，允许用户在预览阶段跳过重建。
- 对极小网格，应优先依赖最大误差比例和包围盒保护，而不是单纯降低目标比例。

[本节为通用性能讨论，不直接分析具体源码行]

## 故障排查指南

常见问题及定位方法如下：

| 现象 | 可能原因 | 排查方向 |
|---|---|---|
| 简化后贴图与颜色错位 | 属性数组长度与顶点数不一致 | 检查 `WeldResult.supported` 与属性数组收集逻辑 |
| 小网格被塌成几个点 | 最大误差比例过大或缺失 | 检查 `maximumErrorRatio` 与 `minimumExtentRatio` |
| 简化结果被回滚 | 三角数为 0、顶点不足或包围盒明显缩小 | 检查 `SimplifyOutcome.rolledBack` |
| 非三角形几何被忽略 | 图元模式不是三角形相关模式 | 检查 `hasOnlyTrianglePrimitives` |
| Strip/Fan 产生多余三角形 | `DrawArrayLengths` 分段未正确展开 | 检查 `forEachTriangle` 的分段逻辑与 `base` 偏移 |
| 跨段生成无效三角形 | 误把多段 strip/fan 当作连续索引 | 确认所有三角形遍历都走 `forEachTriangle` |
| 法线重建后硬边消失 | 折痕角过大 | 调整 `creaseAngleRadians` |
| 操作后画面未刷新 | 未请求渲染 | 检查 UI 层 `requestRender` 调用 |
| 阴影成片发脏 | 焊接后未重建法线 | 检查 `simplifyGeometry` 中的法线重建逻辑 |

**更新** 新增故障排查项：如果简化后出现阴影成片发脏的问题，可能是由于焊接后未重建法线导致的。现在系统会自动检测 `weld.welded` 标志，即使禁用了重建法线选项也会强制重建。

推荐调试步骤：

1. 打印 `WeldResult` 或 `SimplifyOutcome`，确认 `supported`、`applied`、`rolledBack` 与前后顶点/三角形数量。
2. 使用 `countTriangles` 与测试中的几何诊断工具检查索引越界、退化三角形和属性尺寸。
3. 对真实模型运行诊断测试，比较焊接前、焊接后和简化后的表面积与包围盒。
4. 逐步关闭 `rebuildNormals`，判断问题来自简化还是法线重建。
5. 调整 `maximumErrorRatio` 与 `minimumExtentRatio`，观察小网格是否仍被回滚。
6. 对带 strip/fan 的模型单独验证 `DrawArrayLengths` 分段边界，确认没有跨段拼接。
7. 检查 `weld.welded` 标志，确认焊接后是否正确触发了法线重建。

**章节来源**
- [src/render/MeshSimplify.cpp:34-92](file://src/render/MeshSimplify.cpp#L34-L92)
- [src/render/MeshSimplify.cpp:271-366](file://src/render/MeshSimplify.cpp#L271-L366)
- [src/render/MeshSimplify.cpp:383-449](file://src/render/MeshSimplify.cpp#L383-L449)
- [tests/tst_meshops.cpp:303-433](file://tests/tst_meshops.cpp#L303-L433)
- [tests/tst_meshdiag.cpp:411-449](file://tests/tst_meshdiag.cpp#L411-L449)

## 结论

`MeshSimplify` 将网格焊接、边折叠简化和法线重建整合为一个稳定、可测试的几何处理模块。它通过量化顶点合并、统一属性压缩、最大误差保护和包围盒塌陷检测，显著降低了简化过程中出现贴图错位、面片错乱和小网格塌毁的风险。新增的 `forEachTriangle` 模板函数统一处理 OpenSceneGraph 的 `DrawArrayLengths` 原始集，确保 strip 与 fan 的分段边界不被跨段破坏，从而避免生成原模型不存在的三角形。UI 层通过深拷贝与快照机制保证操作可撤销，测试层则持续覆盖历史缺陷和边界情况。

**更新** 最近的修复解决了法线重建逻辑的关键问题：当顶点被焊接到相同位置时，即使禁用重建法线选项也必须重新构建法线，避免着色伪影。同时默认折痕角从π(180°)改为约60°(1.0471975511965976弧度)，以更好地保留硬边同时保持平滑表面。

在实际使用中，建议始终检查 `WeldResult` 与 `SimplifyOutcome` 的状态字段，不要直接使用 `applied == false` 的几何；对复杂模型优先使用合理的 `maximumErrorRatio` 与 `minimumExtentRatio`；对硬边模型选择合适的折痕角，以获得既平滑又保留锐利的法线效果；对包含 strip/fan 的模型，确认三角形遍历与索引重建都经过 `forEachTriangle`，避免跨段拼接带来新的拓扑错误。特别注意，当顶点被焊接后，系统会自动重建法线以确保着色质量，无需手动启用重建法线选项。

[本节为总结性内容，不直接分析具体源码行]