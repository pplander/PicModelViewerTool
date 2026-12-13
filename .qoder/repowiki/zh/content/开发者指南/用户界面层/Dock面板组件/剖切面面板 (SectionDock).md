# 剖切面面板 (SectionDock)

<cite>
**本文引用的文件**   
- [SectionDock.h](file://src/ui/SectionDock.h)
- [SectionDock.cpp](file://src/ui/SectionDock.cpp)
- [OSGWidget.h](file://src/render/OSGWidget.h)
- [OSGWidget.cpp](file://src/render/OSGWidget.cpp)
</cite>

## 目录

1. [简介](#简介)
2. [项目结构中的定位](#项目结构中的定位)
3. [核心组件](#核心组件)
4. [架构总览](#架构总览)
5. [详细组件分析](#详细组件分析)
6. [依赖关系分析](#依赖关系分析)
7. [性能与实时预览机制](#性能与实时预览机制)
8. [数学原理与几何计算](#数学原理与几何计算)
9. [故障排查指南](#故障排查指南)
10. [结论](#结论)
11. [附录：扩展与自定义接口](#附录：扩展与自定义接口)

## 简介

本节文档围绕 `SectionDock` 剖切面控制面板展开，说明其用户界面、参数含义、与渲染引擎的集成方式，以及三维空间中剖切平面的数学原理和实时预览机制。该面板用于控制一个沿坐标轴方向的剖切平面，通过相对位置、轴向选择和法线方向翻转来裁剪模型显示。实际裁剪由底层 `OSGWidget` 使用 OSG 的裁剪平面状态完成，并在每帧根据相机视图矩阵更新眼空间系数。

当前实现提供以下能力：

- 启用或关闭剖切。
- 选择 X、Y、Z 三个轴向之一作为剖切方向。
- 在包围盒范围内以相对比例调节剖切面位置。
- 翻转法线方向，从而切换保留哪一侧的模型。
- 显示当前剖切面在世界坐标系下的数值位置。

## 项目结构中的定位

`SectionDock` 属于用户界面层，位于 `src/ui` 目录中，负责构建 Qt 控件并监听用户输入。它不直接操作 OpenGL 或 OSG 场景图，而是通过持有 `OSGWidget` 指针调用渲染层的公开接口。渲染逻辑集中在 `src/render/OSGWidget.*` 中，包括剖切状态、包围盒计算、眼空间变换、裁剪平面下发等。

```mermaid
graph TB
SectionDock["SectionDock<br/>剖切面控制面板"] --> OSGWidget["OSGWidget<br/>渲染与裁剪入口"]
OSGWidget --> SceneBounds["场景包围盒<br/>sceneBounds()"]
OSGWidget --> StateSet["StateSet<br/>GL_CLIP_PLANE0"]
OSGWidget --> ClipPlaneA["ClipPlane A"]
OSGWidget --> ClipPlaneB["ClipPlane B"]
OSGWidget --> Viewer["osgViewer::Viewer<br/>相机与视图矩阵"]
```

**图表来源**  
- [SectionDock.h:12-36](file://src/ui/SectionDock.h#L12-L36)
- [SectionDock.cpp:13-131](file://src/ui/SectionDock.cpp#L13-L131)
- [OSGWidget.h:105-123](file://src/render/OSGWidget.h#L105-L123)
- [OSGWidget.h:310-318](file://src/render/OSGWidget.h#L310-L318)
- [OSGWidget.cpp:1071-1157](file://src/render/OSGWidget.cpp#L1071-L1157)

**章节来源**  
- [SectionDock.h:1-37](file://src/ui/SectionDock.h#L1-L37)
- [SectionDock.cpp:1-131](file://src/ui/SectionDock.cpp#L1-L131)
- [OSGWidget.h:1-367](file://src/render/OSGWidget.h#L1-L367)
- [OSGWidget.cpp:1071-1157](file://src/render/OSGWidget.cpp#L1071-L1157)

## 核心组件

### SectionDock 剖切面板

`SectionDock` 继承自 `QDockWidget`，是一个可停靠的面板。它包含以下控件：

| 控件 | 类型 | 作用 |
|---|---|---|
| 启用开关 | QCheckBox | 打开或关闭剖切通道 |
| 轴向选择 | QComboBox | 选择 X、Y、Z 轴向 |
| 位置滑块 | QSlider | 在 0 到 1000 之间调节相对位置 |
| 平面数值 | QLabel | 显示当前剖切面世界坐标值 |
| 反向开关 | QCheckBox | 翻转法线方向，切换保留侧 |

面板在语言切换时会重建 UI，并通过 `setSectionEnabled` 同步外部显式入口的状态。所有用户交互最终都转发给 `OSGWidget` 的剖切接口。

**章节来源**  
- [SectionDock.h:12-36](file://src/ui/SectionDock.h#L12-L36)
- [SectionDock.cpp:13-131](file://src/ui/SectionDock.cpp#L13-L131)

### OSGWidget 渲染与裁剪入口

`OSGWidget` 是 OpenGL 与 OSG 的封装类，负责相机、场景、投影、光照、高亮、测量以及剖切面。剖切相关的关键成员包括：

- `m_sectionEnabled`：是否启用剖切。
- `m_sectionAxis`：剖切轴向。
- `m_sectionOffset`：0 到 1 的相对位置。
- `m_sectionFlipped`：是否翻转法线。
- `m_clipPlaneA`、`m_clipPlaneB`：两个 `osg::ClipPlane` 交替使用。
- `m_clipPlaneCurrent`：当前正在使用的裁剪平面指针。

对外暴露的剖切接口包括 `setSectionEnabled`、`sectionAxis`、`setSectionAxis`、`sectionOffset`、`setSectionOffset`、`isSectionFlipped`、`setSectionFlipped`、`sectionPlanePosition`。

**章节来源**  
- [OSGWidget.h:105-123](file://src/render/OSGWidget.h#L105-L123)
- [OSGWidget.h:310-318](file://src/render/OSGWidget.h#L310-L318)

## 架构总览

剖切功能采用“界面层只改参数、渲染层负责几何与 GL 状态”的分层设计。`SectionDock` 不关心裁剪如何工作，只负责把用户意图转换为 `OSGWidget` 的参数变化；`OSGWidget` 负责把相对位置换算为世界坐标，再换算为眼空间裁剪平面系数，并逐帧下发给 OSG 的 `StateSet`。

```mermaid
sequenceDiagram
participant User as "用户"
participant Dock as "SectionDock"
participant Widget as "OSGWidget"
participant Bounds as "场景包围盒"
participant View as "相机视图矩阵"
participant State as "StateSet 与 ClipPlane"
User->>Dock : 调整轴向、位置或翻转
Dock->>Widget : setSectionAxis / setSectionOffset / setSectionFlipped
Widget->>Widget : requestRender()
Widget->>Bounds : sceneBounds()
Widget->>View : 获取视图矩阵
Widget->>State : 更新 GL_CLIP_PLANE0 系数
State-->>User : 下一帧显示裁剪结果
```

**图表来源**  
- [SectionDock.cpp:97-114](file://src/ui/SectionDock.cpp#L97-L114)
- [OSGWidget.cpp:1088-1157](file://src/render/OSGWidget.cpp#L1088-L1157)

## 详细组件分析

### 剖切面板用户界面流程

`buildUi` 创建控件组、绑定事件、初始化控件状态，并在语言切换时重建。启用开关会同时禁用或启用其他控件，避免用户在未启用剖切时产生误解。滑杆值范围是 0 到 1000，内部会除以 1000 后传给 `OSGWidget`。

```mermaid
flowchart TD
Start["构建 UI"] --> Group["创建 Clipping 分组"]
Group --> Enable["添加启用复选框"]
Enable --> Axis["添加轴向下拉框"]
Axis --> Offset["添加位置滑块"]
Offset --> Value["添加平面数值标签"]
Value --> Flip["添加反向复选框"]
Flip --> Connect["连接信号槽"]
Connect --> Apply["应用启用状态"]
Apply --> End["设置 widget 并完成布局"]
```

**图表来源**  
- [SectionDock.cpp:42-118](file://src/ui/SectionDock.cpp#L42-L118)

**章节来源**  
- [SectionDock.cpp:42-118](file://src/ui/SectionDock.cpp#L42-L118)

### 剖切状态与渲染更新

当用户修改任意参数时，`SectionDock` 调用 `OSGWidget` 的对应方法，这些方法会更新内部状态并调用 `requestRender()`。渲染循环会在需要时调用 `updateSectionPlane()`，完成裁剪平面计算与下发。

```mermaid
classDiagram
class SectionDock {
+setSectionEnabled(enabled)
-buildUi()
-updateValueLabel()
-m_osgWidget
-m_enableCheck
-m_axisCombo
-m_offsetSlider
-m_flipCheck
-m_valueLabel
}
class OSGWidget {
+setSectionEnabled(enabled)
+setSectionAxis(axis)
+setSectionOffset(ratio)
+setSectionFlipped(flipped)
+sectionPlanePosition(outValue) bool
-updateSectionPlane()
-m_sectionEnabled
-m_sectionAxis
-m_sectionOffset
-m_sectionFlipped
-m_clipPlaneA
-m_clipPlaneB
-m_clipPlaneCurrent
}
SectionDock --> OSGWidget : "调用剖切接口"
```

**图表来源**  
- [SectionDock.h:12-36](file://src/ui/SectionDock.h#L12-L36)
- [OSGWidget.h:105-123](file://src/render/OSGWidget.h#L105-L123)
- [OSGWidget.h:310-318](file://src/render/OSGWidget.h#L310-L318)
- [OSGWidget.cpp:1088-1157](file://src/render/OSGWidget.cpp#L1088-L1157)

**章节来源**  
- [SectionDock.cpp:21-27](file://src/ui/SectionDock.cpp#L21-L27)
- [OSGWidget.cpp:1088-1157](file://src/render/OSGWidget.cpp#L1088-L1157)

### 剖切平面位置计算

`sectionPlanePosition` 根据当前轴向和相对偏移量，从场景包围盒的最小值和最大值线性插值得到世界坐标值。若包围盒无效，则返回失败。这个值是 UI 上“Plane”标签显示的数值，也是裁剪平面在世界坐标系中的轴分量。

```mermaid
flowchart TD
Entry["进入 sectionPlanePosition"] --> CheckOut{"输出指针有效?"}
CheckOut --> |否| ReturnFalse["返回 false"]
CheckOut --> |是| GetBounds["读取场景包围盒"]
GetBounds --> Valid{"包围盒有效?"}
Valid --> |否| ReturnFalse
Valid --> |是| SelectAxis["按轴向取最小值与最大值"]
SelectAxis --> Interpolate["线性插值得到世界坐标值"]
Interpolate --> WriteOut["写入输出值"]
WriteOut --> ReturnTrue["返回 true"]
```

**图表来源**  
- [OSGWidget.cpp:1071-1086](file://src/render/OSGWidget.cpp#L1071-L1086)

**章节来源**  
- [OSGWidget.cpp:1071-1086](file://src/render/OSGWidget.cpp#L1071-L1086)

### 裁剪平面下发与眼空间变换

`updateSectionPlane` 是每帧调用的核心函数。它首先检查场景内容、查看器和相机是否可用；若剖切未启用或无法计算平面位置，则关闭 `GL_CLIP_PLANE0` 并清空当前裁剪平面指针。否则，它根据轴向和翻转标志构造世界法向量，并以包围盒中心为基础点，替换所选轴分量为剖切面位置。随后，它获取当前视图矩阵，将世界法向量和点变换到眼空间，计算眼空间偏移量，最后把新的 `ClipPlane` 系数应用到场景内容的 `StateSet`。

由于 OSG 的 `StateSet` 通过指针比较判断属性是否变化，原地修改系数不会重新下发，因此代码使用两个 `ClipPlane` 对象交替赋值，确保每帧都能触发状态更新。

```mermaid
flowchart TD
Start["updateSectionPlane"] --> CheckScene{"场景、查看器、相机有效?"}
CheckScene --> |否| Exit["直接返回"]
CheckScene --> |是| GetState["获取场景内容 StateSet"]
GetState --> CheckEnabled{"启用且能计算平面位置?"}
CheckEnabled --> |否| TurnOff["关闭 GL_CLIP_PLANE0"]
TurnOff --> ClearCurrent["清空当前裁剪平面指针"]
ClearCurrent --> Exit
CheckEnabled --> |是| BuildWorld["构造世界法向量与点"]
BuildWorld --> GetView["获取视图矩阵"]
GetView --> Transform["变换到眼空间"]
Transform --> Normalize["归一化法向量"]
Normalize --> ComputeOffset["计算眼空间偏移量"]
ComputeOffset --> SwapPlane["切换到另一个 ClipPlane"]
SwapPlane --> Apply["设置属性并标记 ON"]
Apply --> UpdateCurrent["记录当前裁剪平面指针"]
UpdateCurrent --> Exit
```

**图表来源**  
- [OSGWidget.cpp:1112-1157](file://src/render/OSGWidget.cpp#L1112-L1157)

**章节来源**  
- [OSGWidget.cpp:1112-1157](file://src/render/OSGWidget.cpp#L1112-L1157)

## 依赖关系分析

`SectionDock` 依赖 `OSGWidget` 提供的剖切接口。`OSGWidget` 依赖 OSG 的场景包围盒、相机视图矩阵、`StateSet` 和 `ClipPlane`。这种依赖方向清晰，没有反向依赖，也没有循环引用。

```mermaid
graph LR
SectionDock["SectionDock"] --> OSGWidget["OSGWidget"]
OSGWidget --> OSG_Bounds["osg::BoundingBox"]
OSGWidget --> OSG_View["osgViewer::Viewer"]
OSGWidget --> OSG_State["osg::StateSet"]
OSGWidget --> OSG_Clip["osg::ClipPlane"]
```

**图表来源**  
- [SectionDock.h:9-36](file://src/ui/SectionDock.h#L9-L36)
- [OSGWidget.h:105-123](file://src/render/OSGWidget.h#L105-L123)
- [OSGWidget.h:310-318](file://src/render/OSGWidget.h#L310-L318)

**章节来源**  
- [SectionDock.h:1-37](file://src/ui/SectionDock.h#L1-L37)
- [OSGWidget.h:1-367](file://src/render/OSGWidget.h#L1-L367)

## 性能与实时预览机制

剖切效果是实时预览的。每次用户拖动滑杆、切换轴向或翻转法线，都会调用 `requestRender()`，让渲染循环尽快重绘。裁剪平面系数在 `updateSectionPlane` 中逐帧计算，因为 `glClipPlane` 只在眼坐标系下有效，必须随相机视图矩阵更新。

性能要点如下：

- 相对位置被限制在 0 到 1 之间，避免越界导致包围盒外裁剪。
- 裁剪平面使用双缓冲对象交替赋值，避免 OSG 因指针不变而跳过状态下发。
- 无模型或包围盒无效时直接关闭裁剪通道，减少无效计算。
- 法向量长度小于极小值时提前返回，防止退化法向量导致错误裁剪。
- 剖切仅影响显示，不修改模型数据，因此适合高频交互。

**章节来源**  
- [OSGWidget.cpp:1088-1157](file://src/render/OSGWidget.cpp#L1088-L1157)

## 数学原理与几何计算

### 剖切平面定义

剖切平面由法向量 `n` 和距离 `d` 定义，满足方程：

```
n · p + d = 0
```

其中 `p` 是空间点。对于本实现，法向量沿选定轴向，正负号由翻转标志决定；平面经过的点在包围盒中心基础上替换所选轴分量为剖切面位置。

### 世界坐标到眼坐标的变换

`glClipPlane` 要求系数基于眼坐标系。因此，世界法向量需要通过视图矩阵的旋转部分变换到眼空间，世界点也需要变换到眼空间，然后计算偏移量：

```
eyeNormal = R_view × worldNormal
eyePoint = M_view × worldPoint
eyeOffset = -(eyeNormal · eyePoint)
```

如果视图矩阵不可用或变换后法向量接近零向量，则跳过更新，避免非法裁剪。

### 相对位置到世界坐标的映射

相对偏移量 `ratio` 在 0 到 1 之间，表示剖切面在包围盒该轴上的相对位置：

```
worldValue = min + (max - min) × ratio
```

UI 滑杆使用 0 到 1000，内部除以 1000 后传入 `OSGWidget`。

**章节来源**  
- [OSGWidget.cpp:1071-1086](file://src/render/OSGWidget.cpp#L1071-L1086)
- [OSGWidget.cpp:1112-1157](file://src/render/OSGWidget.cpp#L1112-L1157)

## 故障排查指南

| 现象 | 可能原因 | 处理建议 |
|---|---|---|
| 剖切不生效 | 未启用开关 | 勾选启用，或通过 `setSectionEnabled(true)` 打开 |
| 剖切值显示为短横线 | 场景包围盒无效 | 先加载模型，再调整剖切参数 |
| 视角变化后裁剪错位 | 视图矩阵未更新 | 确认每帧调用 `updateSectionPlane`，并正确获取相机视图矩阵 |
| 裁剪突然消失 | 法向量长度接近零 | 检查视图矩阵是否退化，避免奇异变换 |
| 滑杆调整后无刷新 | 未触发渲染请求 | 确认 `setSectionOffset` 等方法调用了 `requestRender()` |
| 语言切换后控件状态不一致 | UI 重建 | `changeEvent` 会重建 UI 并同步启用状态 |

**章节来源**  
- [SectionDock.cpp:29-40](file://src/ui/SectionDock.cpp#L29-L40)
- [OSGWidget.cpp:1071-1157](file://src/render/OSGWidget.cpp#L1071-L1157)

## 结论

`SectionDock` 提供了简洁直观的剖切面控制面板，把用户操作转化为 `OSGWidget` 的剖切参数。`OSGWidget` 负责把相对位置换算为世界坐标，再换算为眼空间裁剪平面系数，并逐帧下发给 OSG 的 `StateSet`。该实现聚焦于单轴向、单平面的实时裁剪，适合快速查看模型内部结构。未来如需多剖切面、自定义法向量或更复杂的裁剪算法，可在 `OSGWidget` 中扩展多个裁剪平面通道，并在 `SectionDock` 中增加对应的参数控件。

## 附录：扩展与自定义接口

### 当前可扩展点

- 多剖切面：当前使用 `GL_CLIP_PLANE0`，可通过新增 `ClipPlane` 对象和 `StateSet` 属性支持更多平面。
- 自定义法向量：当前法向量固定为轴向，可在 `OSGWidget` 中增加法向量输入接口。
- 透明度控制：当前剖切仅裁剪显示，不改变材质透明度；可在材质或后处理通道中加入半透明遮罩。
- 平面指示器：可在叠加层绘制剖切平面网格，辅助定位。
- 距离测量：现有测量模块可用于测量点到剖切面的距离。

### 开发建议

- 保持界面层只改参数，渲染层负责几何与 GL 状态。
- 所有剖切参数变更都应调用 `requestRender()`，保证实时预览。
- 裁剪平面系数必须在眼空间计算，并逐帧更新。
- 使用双缓冲 `ClipPlane` 对象，避免 OSG 指针比较导致的更新遗漏。
- 对包围盒无效、视图矩阵退化、法向量接近零等边界情况做保护。

**章节来源**  
- [SectionDock.h:12-36](file://src/ui/SectionDock.h#L12-L36)
- [SectionDock.cpp:42-131](file://src/ui/SectionDock.cpp#L42-L131)
- [OSGWidget.h:105-123](file://src/render/OSGWidget.h#L105-L123)
- [OSGWidget.cpp:1071-1157](file://src/render/OSGWidget.cpp#L1071-L1157)