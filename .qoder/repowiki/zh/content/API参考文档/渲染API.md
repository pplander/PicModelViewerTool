# 渲染API

<cite>
**本文档引用的文件**   
- [OSGWidget.h](file://src/render/OSGWidget.h)
- [OSGWidget.cpp](file://src/render/OSGWidget.cpp)
- [PreProcessManager.h](file://src/render/PreProcessManager.h)
- [PreProcessManager.cpp](file://src/render/PreProcessManager.cpp)
- [PostProcessManager.h](file://src/render/PostProcessManager.h)
- [PostProcessManager.cpp](file://src/render/PostProcessManager.cpp)
- [PickService.h](file://src/render/PickService.h)
- [PickService.cpp](file://src/render/PickService.cpp)
- [HighlightBuilder.h](file://src/render/HighlightBuilder.h)
- [HighlightBuilder.cpp](file://src/render/HighlightBuilder.cpp)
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

## 简介

本渲染API围绕 OSG 与 Qt 的 OpenGL 集成，提供完整的三维模型查看能力。整体由五个关键类组成：

- **OSGWidget**：基于 `QOpenGLWidget` 的渲染容器，负责场景初始化、相机控制、渲染循环、事件处理、测量与剖切等视图功能。
- **PreProcessManager**：前处理管理器，通过顶点与片段着色器对模型进行材质增强、环境氛围和动画变形等效果。
- **PostProcessManager**：后处理管理器，使用离屏 RTT 纹理 + 全屏四边形 + 单着色器实现屏幕空间特效。
- **PickService**：拾取服务，把控件坐标转换为世界射线，并返回可选择的节点或首次命中点。
- **HighlightBuilder**：高亮构建器，计算包围盒、局部到场景变换，并生成蓝色线框几何用于选中反馈。

这些组件共同构成“场景 → 前处理 → 可选后处理 → 屏幕输出”的渲染管线，同时为交互、选择、高亮、测量、剖切、出图等功能提供支持。

## 项目结构

渲染相关代码集中在 `src/render` 目录中，按职责划分为渲染容器、前处理、后处理、拾取和高亮构建。UI 层通过 `OSGWidget` 暴露统一接口，业务逻辑无需直接操作 OSG 内部对象。

```mermaid
graph TB
OSG["OSGWidget<br/>渲染容器"] --> Pre["PreProcessManager<br/>前处理"]
OSG --> Post["PostProcessManager<br/>后处理"]
OSG --> Pick["PickService<br/>拾取服务"]
OSG --> Highlight["HighlightBuilder<br/>高亮构建"]
Pre --> ShaderPre["顶点与片段着色器<br/>材质与环境效果"]
Post --> ShaderPost["全屏滤镜着色器<br/>屏幕空间特效"]
Pick --> Intersector["LineSegmentIntersector<br/>射线求交"]
Highlight --> Geode["线框Geode<br/>选中视觉反馈"]
```

**图表来源**
- [OSGWidget.h:34-366](file://src/render/OSGWidget.h#L34-L366)
- [PreProcessManager.h:10-114](file://src/render/PreProcessManager.h#L10-L114)
- [PostProcessManager.h:20-107](file://src/render/PostProcessManager.h#L20-L107)
- [PickService.h:13-38](file://src/render/PickService.h#L13-L38)
- [HighlightBuilder.h:9-26](file://src/render/HighlightBuilder.h#L9-L26)

**章节来源**
- [OSGWidget.h:34-366](file://src/render/OSGWidget.h#L34-L366)
- [PreProcessManager.h:10-114](file://src/render/PreProcessManager.h#L10-L114)
- [PostProcessManager.h:20-107](file://src/render/PostProcessManager.h#L20-L107)
- [PickService.h:13-38](file://src/render/PickService.h#L13-L38)
- [HighlightBuilder.h:9-26](file://src/render/HighlightBuilder.h#L9-L26)

## 核心组件

### OSGWidget：渲染容器

`OSGWidget` 是渲染系统的入口。它继承 `QOpenGLWidget`，内部持有 `osgViewer::Viewer`、嵌入式图形窗口、光源、显示模式、相机操纵器、剖切面、测量系统、前处理和后处理管理器。

主要职责包括：

- 场景数据设置与追加。
- 显示模式切换：实体、线框、点、实体加线框。
- 相机控制：轨迹球、飞行、驾驶、地形操纵器；标准视图；正交投影。
- 背景色、光照开关、纹理开关、背面绘制开关。
- 离屏出图。
- 剖切面启用、轴向、偏移、翻转。
- 距离、角度、面积测量。
- 节点选择与高亮。
- 按需渲染调度，避免静态场景持续满帧重绘。
- 键盘事件转发给 OSG 内置处理器。

**章节来源**
- [OSGWidget.h:34-366](file://src/render/OSGWidget.h#L34-L366)
- [OSGWidget.cpp:192-221](file://src/render/OSGWidget.cpp#L192-L221)
- [OSGWidget.cpp:391-454](file://src/render/OSGWidget.cpp#L391-L454)
- [OSGWidget.cpp:475-592](file://src/render/OSGWidget.cpp#L475-L592)
- [OSGWidget.cpp:599-644](file://src/render/OSGWidget.cpp#L599-L644)
- [OSGWidget.cpp:646-800](file://src/render/OSGWidget.cpp#L646-L800)

### PreProcessManager：前处理管理器

`PreProcessManager` 在模型渲染前注入自定义程序，支持三类效果：

- 渲染风格：Phong 增强、卡通、半兰伯特、各向异性高光、次表面散射、边缘光、材质捕获、金属度、描边、线框覆盖。
- 材质特效：X光、全息、能量护盾、溶解、冻结、熔岩、迷彩、水晶玻璃。
- 环境氛围：距离雾、高度雾、大气散射、地面雾。
- 动画变形：顶点波动、旗帜飘动、水面波纹、脉冲呼吸、扫描线、电弧、燃烧、故障、爆炸。
- 可视化诊断：法线可视化、深度可视化、顶点颜色可视化、UV 可视化、面朝向、高度着色。

它通过 `attach` 把程序绑定到场景中的每个 `StateSet`，并通过 uniform 数组传递效果掩码、参数、颜色和全局时间。

**章节来源**
- [PreProcessManager.h:10-114](file://src/render/PreProcessManager.h#L10-L114)
- [PreProcessManager.cpp:515-687](file://src/render/PreProcessManager.cpp#L515-L687)

### PostProcessManager：后处理管理器

`PostProcessManager` 使用一张颜色纹理和一张深度纹理作为 RTT 目标，先把模型内容渲染到离屏缓冲区，再用全屏四边形 + 单个片段着色器叠加多种屏幕空间特效。

支持的特效包括边缘检测、SSAO、泛光、灰度、棕褐色、电影风格、冷色调、暖色调、高对比度、去饱和、反色、色差、色彩分离、赛博朋克、水墨、油画、夜视、热成像、胶片颗粒、色彩校正、运动模糊、HDR 色调映射。

所有特效共用一个 `uEffectMask` 位掩码，因此多层滤镜可以在一次全屏 pass 中生效，减少额外 FBO 往返。

**章节来源**
- [PostProcessManager.h:20-107](file://src/render/PostProcessManager.h#L20-L107)
- [PostProcessManager.cpp:261-585](file://src/render/PostProcessManager.cpp#L261-L585)

### PickService：拾取服务

`PickService` 是纯静态工具类，负责：

- 从控件像素坐标构造世界射线。
- 使用 `LineSegmentIntersector` 对内容根做求交。
- 从命中结果中挑选最具体的可选节点。
- 返回首次命中的世界坐标。

它不持有场景状态，也不依赖嵌套相机，因此即使后处理开启、模型挂在 RTT 相机下也能正确求交。

**章节来源**
- [PickService.h:13-38](file://src/render/PickService.h#L13-L38)
- [PickService.cpp:10-116](file://src/render/PickService.cpp#L10-L116)

### HighlightBuilder：高亮构建器

`HighlightBuilder` 提供无状态的几何构建方法：

- 计算节点局部坐标系下的包围盒。
- 计算节点局部到场景内容根的变换矩阵。
- 根据世界包围盒生成带高亮掩码的蓝色线框 `Geode`。

该构建器只负责几何与矩阵，不负责场景挂载；`OSGWidget` 负责把结果挂到覆盖层。

**章节来源**
- [HighlightBuilder.h:9-26](file://src/render/HighlightBuilder.h#L9-L26)
- [HighlightBuilder.cpp:11-109](file://src/render/HighlightBuilder.cpp#L11-L109)

## 架构总览

下图展示渲染管线与交互流程。场景数据进入 `OSGWidget`，可选择经过前处理着色器，再进入后处理 RTT 链，最终输出到窗口或离屏图像。拾取和高亮作为独立服务与构建器，与渲染管线解耦。

```mermaid
graph TB
Scene["用户场景Node"] --> ContentRoot["内容根Group"]
ContentRoot --> PrePass["PreProcessManager<br/>前处理着色器"]
PrePass --> RTT["PostProcessManager<br/>RTT颜色与深度纹理"]
RTT --> PostPass["全屏四边形<br/>后处理滤镜"]
PostPass --> Window["QOpenGLWidget<br/>窗口输出"]
PostPass --> Image["离屏Image<br/>renderToImage"]
Mouse["鼠标与键盘事件"] --> OSGW["OSGWidget事件处理"]
OSGW --> Pick["PickService<br/>射线求交"]
Pick --> Select["可选节点"]
Select --> Highlight["HighlightBuilder<br/>线框高亮"]
Highlight --> Overlay["高亮覆盖层"]
```

**图表来源**
- [OSGWidget.cpp:475-592](file://src/render/OSGWidget.cpp#L475-L592)
- [PostProcessManager.cpp:369-472](file://src/render/PostProcessManager.cpp#L369-L472)
- [PickService.cpp:10-75](file://src/render/PickService.cpp#L10-L75)
- [HighlightBuilder.cpp:60-109](file://src/render/HighlightBuilder.cpp#L60-L109)

## 详细组件分析

### OSGWidget 渲染容器

#### 3D 场景初始化

`initViewer` 创建 `osgViewer::Viewer` 和嵌入式图形窗口，设置双缓冲、多重采样、视口、清屏颜色、近远平面策略、相机操纵器、线程模型和光源。它还注册了统计、线程、截图、帮助、LOD、相机路径录制等内置事件处理器。

`setSceneData` 负责替换场景：先停止定时器，再拆掉旧的后处理链，清除选择与测量，重建覆盖层，优化场景图，必要时用 Group 包裹叶子节点，最后把内容根挂到场景包装层并调用 `fitToView`。

#### 相机控制

相机控制通过 `ManipulatorType` 枚举切换轨迹球、飞行、驾驶、地形四种操纵器。`StandardView` 提供前、后、左、右、上、下、等轴测七种标准视角。`setOrthographicProjection` 切换透视与正交投影，正交模式下每帧更新投影以跟随缩放。

#### 渲染循环

渲染采用按需调度：

- `requestRender()` 立即调用 `update()` 保证当前帧可见，并唤醒渲染循环。
- `holdContinuousRendering(milliseconds)` 用于相机路径回放等需要连续出帧的场景。
- `ensureRenderLoop()` 启动 16ms 定时器，并在静默时关闭定时器。
- `needsContinuousFrames()` 判断是否需要连续帧：显式保持、场景动画、前处理或后处理启用效果。

#### 事件处理

鼠标事件用于拾取、拖拽、滚轮缩放；键盘事件通过 `sendOSGKeyEvent` 转发给 OSG 事件处理器。特殊键如全屏、退出、窗口缩放会发出信号交由主窗口处理。

#### 测量与剖切

测量支持距离、角度、面积三种模式，结果保存在 `MeasureItem` 列表中，并通过透明叠加层绘制。剖切面使用两个 `ClipPlane` 交替更新眼空间系数，支持 X/Y/Z 轴向、相对偏移和翻转。

#### 离屏出图

`renderToImage` 以指定宽高渲染当前视角，支持透明背景。成功后由调用方接管返回的 `osg::Image` 指针。

```mermaid
sequenceDiagram
participant UI as "界面"
participant Widget as "OSGWidget"
participant Viewer as "osgViewer : : Viewer"
participant Pre as "PreProcessManager"
participant Post as "PostProcessManager"
participant GL as "OpenGL窗口"
UI->>Widget : setSceneData(场景节点)
Widget->>Widget : 清理旧选择与测量
Widget->>Widget : 优化场景图并重建覆盖层
Widget->>Viewer : setSceneData(场景包装层)
Widget->>Pre : attach(若启用了前处理)
Widget->>Post : ensurePostProcessInitialized(若启用了后处理)
Widget->>GL : requestRender()
GL-->>Widget : paintGL()
Widget->>Viewer : 执行一帧渲染
Viewer-->>Pre : 应用前处理uniform
Viewer-->>Post : 渲染RTT与全屏滤镜
Post-->>GL : 输出到颜色附件0
```

**图表来源**
- [OSGWidget.cpp:475-592](file://src/render/OSGWidget.cpp#L475-L592)
- [OSGWidget.cpp:231-308](file://src/render/OSGWidget.cpp#L231-L308)
- [PreProcessManager.cpp:525-602](file://src/render/PreProcessManager.cpp#L525-L602)
- [PostProcessManager.cpp:369-472](file://src/render/PostProcessManager.cpp#L369-L472)

**章节来源**
- [OSGWidget.h:34-366](file://src/render/OSGWidget.h#L34-L366)
- [OSGWidget.cpp:192-221](file://src/render/OSGWidget.cpp#L192-L221)
- [OSGWidget.cpp:391-454](file://src/render/OSGWidget.cpp#L391-L454)
- [OSGWidget.cpp:475-592](file://src/render/OSGWidget.cpp#L475-L592)
- [OSGWidget.cpp:599-644](file://src/render/OSGWidget.cpp#L599-L644)
- [OSGWidget.cpp:646-800](file://src/render/OSGWidget.cpp#L646-L800)

### PreProcessManager 前处理管理器

#### 接口方法

| 方法 | 作用 | 关键参数 |
|---|---|---|
| `attach(osg::Group* root)` | 把着色器程序绑定到场景中的每个 StateSet | 场景根节点 |
| `detach()` | 移除已绑定的属性和 uniform | 无 |
| `updateTime(float t)` | 更新全局时间 uniform | 时间值 |
| `setEffectEnabled(Effect e, bool on)` | 启用或禁用某个效果 | 效果枚举、开关 |
| `setEffectParam0(Effect e, float v)` | 设置第一个浮点参数 | 效果枚举、参数值 |
| `setEffectParam1(Effect e, float v)` | 设置第二个浮点参数 | 效果枚举、参数值 |
| `setEffectColor(Effect e, float r, float g, float b)` | 设置效果颜色 | 效果枚举、RGB |
| `isEffectEnabled(Effect e)` | 查询效果是否启用 | 效果枚举 |
| `effectParam0 / effectParam1` | 读取参数 | 效果枚举 |
| `hasEnabledEffects()` | 判断是否有任意效果启用 | 无 |

#### 参数配置

每个效果最多有两个浮点参数和一个颜色。参数通过 `uParam0[64]`、`uParam1[64]`、`uColor[64]` 三个 uniform 数组批量同步。效果启用状态通过 `uEffectMask0` 和 `uEffectMask1` 两个整数掩码传入着色器。

#### 回调机制

`PreProcessManager` 没有 Qt 信号回调，而是通过 uniform 同步和 `updateTime` 驱动动画。`OSGWidget` 在场景切换时调用 `attach`，在每帧渲染前推进时间。

#### 集成方式

`OSGWidget::setSceneData` 在设置新场景后，如果前处理有启用效果，则把内容根传给 `attach`。`PreProcessManager` 遍历场景收集所有 `StateSet`，并为每个 StateSet 添加程序、uniform 和基础纹理引用。

```mermaid
flowchart TD
Start["attach(root)"] --> Collect["遍历场景收集StateSet"]
Collect --> HasState{"找到StateSet?"}
HasState --> |否| AddRoot["为根创建StateSet"]
HasState --> |是| Bind["为每个StateSet绑定Program和Uniform"]
AddRoot --> Bind
Bind --> Sync["syncUniforms()"]
Sync --> Mask["计算uEffectMask0/1"]
Mask --> Params["写入uParam0/1/uColor"]
Params --> Done["完成绑定"]
```

**图表来源**
- [PreProcessManager.cpp:525-602](file://src/render/PreProcessManager.cpp#L525-L602)
- [PreProcessManager.cpp:655-687](file://src/render/PreProcessManager.cpp#L655-L687)

**章节来源**
- [PreProcessManager.h:10-114](file://src/render/PreProcessManager.h#L10-L114)
- [PreProcessManager.cpp:515-687](file://src/render/PreProcessManager.cpp#L515-L687)

### PostProcessManager 后处理管理器

#### 接口方法

| 方法 | 作用 | 关键参数 |
|---|---|---|
| `setup(sceneWrapper, contentToRender, viewer, w, h)` | 建立 RTT 相机和后处理相机 | 场景包装层、待渲染内容、Viewer、宽高 |
| `detach(sceneWrapper)` | 拆掉 RTT 链并恢复原场景 | 场景包装层 |
| `resize(w, h)` | 调整纹理尺寸和视口 | 宽高 |
| `updateTime(t)` | 更新时间和相机矩阵 | 时间 |
| `setEffectEnabled(Effect e, bool on)` | 启用或禁用特效 | 效果枚举、开关 |
| `setEffectParam0 / setEffectParam1` | 设置特效参数 | 效果枚举、参数值 |
| `isInitialized()` | 判断是否已初始化 | 无 |
| `hasEnabledEffects()` | 判断是否有特效启用 | 无 |

#### 渲染管线

后处理管线包含三个阶段：

1. RTT 相机：镜像主相机视角，把模型内容和高亮覆盖层渲染到颜色与深度纹理。
2. 全屏四边形：使用 `createFullscreenQuad` 生成的三角形条带。
3. 后处理相机：把滤镜结果输出到 QOpenGLWidget 管理的颜色附件 0。

#### 性能优化

- 所有特效共用一个片段着色器，通过 `uEffectMask` 位掩码控制启用项。
- 单次全屏 pass 完成多个滤镜，避免多次 FBO 往返。
- 纹理使用线性过滤和 CLAMP_TO_EDGE，避免边界采样问题。
- 深度纹理使用 NEAREST 过滤，适合 SSAO 和边缘检测。

```mermaid
sequenceDiagram
participant Widget as "OSGWidget"
participant Post as "PostProcessManager"
participant RTT as "RTT相机"
participant Quad as "全屏四边形"
participant Screen as "屏幕输出"
Widget->>Post : setup(sceneWrapper, contentToRender, viewer, w, h)
Post->>Post : 创建颜色与深度纹理
Post->>RTT : 附加纹理并挂载内容
Post->>Quad : 创建全屏四边形
Post->>Screen : 创建后处理相机
Note over Post,Screen : 主相机只渲染RTT与后处理相机
Widget->>Post : updateTime(t)
Post->>RTT : 同步视图与投影矩阵
RTT-->>Post : 离屏颜色与深度
Post->>Screen : 应用滤镜并输出
```

**图表来源**
- [PostProcessManager.cpp:369-472](file://src/render/PostProcessManager.cpp#L369-L472)
- [PostProcessManager.cpp:524-585](file://src/render/PostProcessManager.cpp#L524-L585)

**章节来源**
- [PostProcessManager.h:20-107](file://src/render/PostProcessManager.h#L20-L107)
- [PostProcessManager.cpp:261-585](file://src/render/PostProcessManager.cpp#L261-L585)

### PickService 拾取服务

#### 接口方法

| 方法 | 作用 | 关键参数 |
|---|---|---|
| `intersect(viewer, contentRoot, viewportSize, devicePixelRatio, x, y, traversalMask)` | 构造世界射线并对内容根求交 | Viewer、内容根、视口大小、设备像素比、像素坐标、遍历掩码 |
| `selectableNode(intersector, contentRoot, excludedMask)` | 从命中结果中选择最具体节点 | 求交器、内容根、排除掩码 |
| `firstWorldPoint(intersector, outPoint)` | 获取首次命中世界坐标 | 求交器、输出点 |

#### 坐标转换

拾取过程把控件像素坐标乘以设备像素比，再翻转为 OpenGL Y 方向。通过窗口矩阵、投影矩阵、视图矩阵的逆矩阵，把屏幕点反投影到世界空间。起点使用相机眼点而非近平面，以避免自动近远平面导致的命中比率问题。

#### 碰撞检测

求交使用 `LineSegmentIntersector`，远端距离取场景包围球半径的 100 倍加上相机到场景中心的距离，确保能穿过整个模型。`selectableNode` 从叶子往根遍历，跳过相机、高亮覆盖层和被排除掩码屏蔽的节点。

```mermaid
flowchart TD
Input["控件坐标x,y"] --> DPR["乘以设备像素比"]
DPR --> FlipY["翻转为OpenGL Y"]
FlipY --> Inverse["计算窗口×投影×视图的逆矩阵"]
Inverse --> NearMid["取近平面和中间点"]
NearMid --> Direction["计算射线方向"]
Direction --> Eye["使用相机眼点作为起点"]
Eye --> Far["计算远端点"]
Far --> Intersect["LineSegmentIntersector求交"]
Intersect --> Result{"有命中?"}
Result --> |是| Select["selectableNode选择节点"]
Result --> |否| None["返回空"]
```

**图表来源**
- [PickService.cpp:10-75](file://src/render/PickService.cpp#L10-L75)
- [PickService.cpp:77-116](file://src/render/PickService.cpp#L77-L116)

**章节来源**
- [PickService.h:13-38](file://src/render/PickService.h#L13-L38)
- [PickService.cpp:10-116](file://src/render/PickService.cpp#L10-L116)

### HighlightBuilder 高亮构建器

#### 接口方法

| 方法 | 作用 | 关键参数 |
|---|---|---|
| `localBounds(node)` | 计算局部包围盒 | 节点 |
| `localToScene(node, sceneRoot)` | 计算局部到场景变换矩阵 | 节点、场景根 |
| `buildBoundingBoxGeode(bb)` | 生成蓝色线框Geode | 世界包围盒 |

#### 选中效果

`buildBoundingBoxGeode` 生成 12 条边的线框几何，使用 `GL_LINES` 绘制 24 个顶点。线框设置为无光照、蓝色、宽度 2.0，并使用负多边形偏移让线框始终压在模型表面之上。节点掩码使用 `kMask`，确保拾取和场景树都排除高亮覆盖层。

#### 动画支持

高亮构建器本身不包含动画，但 `OSGWidget` 会在选择变化时重新计算包围盒并重建线框。前处理和后处理的动画效果由各自的时间 uniform 驱动，不影响高亮几何。

```mermaid
classDiagram
class HighlightBuilder {
+kMask : unsigned int
+localBounds(node) BoundingBox
+localToScene(node, sceneRoot) Matrix
+buildBoundingBoxGeode(bb) Geode
}
class OSGWidget {
+selectNode(node) void
+clearSelection() void
+getSelectedNode() Node
+HIGHLIGHT_NODE_MASK : unsigned int
}
OSGWidget --> HighlightBuilder : "使用"
```

**图表来源**
- [HighlightBuilder.h:9-26](file://src/render/HighlightBuilder.h#L9-L26)
- [HighlightBuilder.cpp:11-109](file://src/render/HighlightBuilder.cpp#L11-L109)
- [OSGWidget.h:179-186](file://src/render/OSGWidget.h#L179-L186)

**章节来源**
- [HighlightBuilder.h:9-26](file://src/render/HighlightBuilder.h#L9-L26)
- [HighlightBuilder.cpp:11-109](file://src/render/HighlightBuilder.cpp#L11-L109)

## 依赖关系分析

```mermaid
graph LR
OSG["OSGWidget"] --> Pre["PreProcessManager"]
OSG --> Post["PostProcessManager"]
OSG --> Pick["PickService"]
OSG --> High["HighlightBuilder"]
Pre --> Shader["GLSL着色器"]
Post --> Shader
Pick --> Inter["LineSegmentIntersector"]
High --> Geo["Geometry与Geode"]
```

**图表来源**
- [OSGWidget.h:27-31](file://src/render/OSGWidget.h#L27-L31)
- [PreProcessManager.cpp:1-8](file://src/render/PreProcessManager.cpp#L1-L8)
- [PostProcessManager.cpp:1-10](file://src/render/PostProcessManager.cpp#L1-L10)
- [PickService.cpp:1-7](file://src/render/PickService.cpp#L1-L7)
- [HighlightBuilder.cpp:1-9](file://src/render/HighlightBuilder.cpp#L1-L9)

### 耦合与内聚

- `OSGWidget` 是中心协调者，耦合度较高，但职责清晰。
- `PreProcessManager` 和 `PostProcessManager` 通过 uniform 与着色器通信，与场景松耦合。
- `PickService` 是纯静态工具，无状态、低耦合。
- `HighlightBuilder` 是无状态构建器，只负责几何生成。

### 外部依赖

- OSG：场景图、相机、着色器、求交、优化器。
- Qt：`QOpenGLWidget`、事件、定时器、绘图。
- OpenGL：FBO、纹理、多采样、颜色附件。

**章节来源**
- [OSGWidget.h:3-26](file://src/render/OSGWidget.h#L3-L26)
- [PreProcessManager.cpp:1-8](file://src/render/PreProcessManager.cpp#L1-L8)
- [PostProcessManager.cpp:1-10](file://src/render/PostProcessManager.cpp#L1-L10)
- [PickService.cpp:1-7](file://src/render/PickService.cpp#L1-L7)
- [HighlightBuilder.cpp:1-9](file://src/render/HighlightBuilder.cpp#L1-L9)

## 性能考虑

### 渲染循环优化

`OSGWidget` 默认启用按需渲染。当场景静止且没有动画、前处理或后处理效果时，定时器会自动停止，避免笔记本耗电和风扇持续运转。若需要连续出帧，应调用 `holdContinuousRendering`，例如相机路径回放。

### 场景优化

`optimizeSceneGraph` 使用安全的优化标志，避免破坏动态 Geometry。它共享重复状态、检查几何、优化纹理设置、移除冗余节点、合并相邻 LOD、扁平化静态变换。

### 前处理优化

`PreProcessManager` 通过 uniform 数组批量同步参数，避免逐效果单独上传。效果掩码使用两个整数位掩码，GPU 分支开销较低。

### 后处理优化

`PostProcessManager` 所有特效共用一个片段着色器，通过位掩码控制启用项，减少 FBO 往返。SSAO 使用 8 个采样点，Bloom 使用 5×5 邻域，可根据性能需求降低采样数。

### 内存与资源

- 离屏纹理在 `resize` 时更新尺寸，避免频繁重建。
- 高亮线框只在选择变化时重建。
- 线框覆盖层在非 Solid+Wireframe 模式下销毁，避免多余内存占用。

### 建议

- 大场景优先使用实体模式，线框和点模式会增加 GPU 压力。
- 同时启用多个后处理特效会降低帧率，建议按需组合。
- 离屏出图时使用合理分辨率，避免过大纹理占用显存。
- 测量结果较多时注意叠加层重绘开销。

## 故障排查指南

### 画面花屏或黑屏

可能原因：

- 未正确设置颜色附件。`OSGWidget` 和 `PostProcessManager` 都显式设置 `GL_COLOR_ATTACHMENT0`，因为 QOpenGLWidget 的渲染目标是 Qt 管理的 FBO。
- 后处理未初始化就尝试渲染。应先调用 `ensurePostProcessInitialized`。
- 纹理尺寸异常。`PostProcessManager::resize` 会把宽高限制为正数。

### 拾取失败

可能原因：

- 内容根为空或未设置。
- 视口大小为 0。
- 设备像素比为 0。
- 遍历掩码排除了目标节点。
- 命中节点被排除掩码屏蔽。

### 高亮框消失

可能原因：

- 后处理开启后，高亮覆盖层必须包含在 RTT 相机渲染范围内。`PostProcessManager` 使用 `kHighlightMask` 确保高亮框参与离屏渲染。
- 高亮节点掩码与 `OSGWidget::HIGHLIGHT_NODE_MASK` 不一致。

### 动画冻结

可能原因：

- 场景自带 osgAnimation 内容，但渲染循环已停止。`detectSceneAnimation` 会检测动画管理器，`needsContinuousFrames` 会保持连续出帧。
- 前处理或后处理效果启用，但时间 uniform 未更新。`updateTime` 必须在每帧调用。

### 剖切面无效果

可能原因：

- 剖切面未启用。
- 轴向设置错误。
- 偏移超出包围盒范围。
- 眼空间系数未逐帧更新。

**章节来源**
- [OSGWidget.cpp:391-454](file://src/render/OSGWidget.cpp#L391-L454)
- [OSGWidget.cpp:475-592](file://src/render/OSGWidget.cpp#L475-L592)
- [PostProcessManager.cpp:369-472](file://src/render/PostProcessManager.cpp#L369-L472)
- [PickService.cpp:10-75](file://src/render/PickService.cpp#L10-L75)
- [HighlightBuilder.cpp:60-109](file://src/render/HighlightBuilder.cpp#L60-L109)

## 结论

PicModelViewerTool 的渲染API以 `OSGWidget` 为核心，结合 `PreProcessManager`、`PostProcessManager`、`PickService` 和 `HighlightBuilder`，提供了完整的三维模型查看、交互和视觉效果能力。

设计上的关键优势包括：

- 按需渲染降低静态场景功耗。
- 前处理与后处理分离，便于扩展效果。
- 拾取服务与渲染管线解耦，支持后处理场景下的正确求交。
- 高亮构建器无状态，便于复用和测试。
- 通过 uniform 掩码和批量同步提升 GPU 效率。

使用时建议根据场景复杂度选择合适的显示模式，谨慎组合后处理特效，并在需要连续动画时显式保持渲染循环。遇到问题时，优先检查视口、像素比、掩码、初始化和时间更新等常见环节。