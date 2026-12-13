# 后处理面板 (PostProcessDock)

<cite>
**本文引用的文件**   
- [PostProcessDock.h](file://src/ui/PostProcessDock.h)
- [PostProcessDock.cpp](file://src/ui/PostProcessDock.cpp)
- [PostProcessManager.h](file://src/render/PostProcessManager.h)
- [PostProcessManager.cpp](file://src/render/PostProcessManager.cpp)
- [OSGWidget.h](file://src/render/OSGWidget.h)
- [OSGWidget.cpp](file://src/render/OSGWidget.cpp)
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
10. [附录：效果配置建议与调优技巧](#附录：效果配置建议与调优技巧)

## 简介
本技术文档围绕“后处理面板 PostProcessDock”展开，系统说明其界面组织、参数绑定与实时预览机制，以及与渲染管线中“后处理管理器 PostProcessManager”的集成方式。文档还涵盖效果链顺序控制、相互影响、性能监控与优化策略，并提供自定义后处理效果的扩展指南和不同场景下的配置建议。

## 项目结构
后处理相关代码主要分布在 UI 层与渲染层两个目录：
- UI 层：PostProcessDock 负责构建滤镜开关与滑杆界面，并将用户操作映射到 PostProcessManager 的参数接口。
- 渲染层：PostProcessManager 维护 RTT（离屏渲染目标）相机、全屏 Quad 与单片元着色器，通过位掩码统一启用/禁用各效果；OSGWidget 负责 Viewer、相机、按需渲染调度以及前后处理初始化与生命周期管理。

```mermaid
graph TB
A["PostProcessDock<br/>UI 面板"] --> B["PostProcessManager<br/>后处理管理器"]
B --> C["RTT 相机 + 颜色/深度纹理"]
B --> D["全屏 Quad + 单着色器"]
E["OSGWidget<br/>渲染宿主"] --> B
E --> F["Viewer / Camera<br/>主相机"]
F --> C
D --> G["屏幕输出"]
```

**图示来源**
- [PostProcessDock.cpp:37-102](file://src/ui/PostProcessDock.cpp#L37-L102)
- [PostProcessManager.cpp:369-472](file://src/render/PostProcessManager.cpp#L369-L472)
- [OSGWidget.cpp:579-589](file://src/render/OSGWidget.cpp#L579-L589)

**章节来源**
- [PostProcessDock.h:14-47](file://src/ui/PostProcessDock.h#L14-L47)
- [PostProcessDock.cpp:15-204](file://src/ui/PostProcessDock.cpp#L15-L204)
- [PostProcessManager.h:16-107](file://src/render/PostProcessManager.h#L16-L107)
- [PostProcessManager.cpp:27-259](file://src/render/PostProcessManager.cpp#L27-L259)
- [OSGWidget.h:187-194](file://src/render/OSGWidget.h#L187-L194)
- [OSGWidget.cpp:579-589](file://src/render/OSGWidget.cpp#L579-L589)

## 核心组件
- PostProcessDock：以分组形式组织“风格化/色彩/镜头胶片/视觉”四类效果，每个效果一行包含开关与一个或两个滑杆。首次构建时把默认值写入管理器，语言切换时重建 UI 并读回当前值。
- PostProcessManager：封装 RTT 相机、全屏 Quad、Uniform 数组与位掩码，提供 setEffectEnabled/setEffectParam0/setEffectParam1 等接口，并在每帧更新分辨率与时间 uniform。
- OSGWidget：创建并持有 PostProcessManager，负责在场景变化、窗口尺寸变化、离屏模式切换时重建或调整 RTT 链，同时驱动按需渲染循环。

关键职责划分：
- UI 只负责参数采集与触发刷新，不直接操作 GL。
- 管理器负责状态存储、Uniform 下发与管线装配。
- 宿主负责生命周期、相机同步与渲染调度。

**章节来源**
- [PostProcessDock.cpp:104-203](file://src/ui/PostProcessDock.cpp#L104-L203)
- [PostProcessManager.h:50-107](file://src/render/PostProcessManager.h#L50-L107)
- [PostProcessManager.cpp:566-584](file://src/render/PostProcessManager.cpp#L566-L584)
- [OSGWidget.h:187-194](file://src/render/OSGWidget.h#L187-L194)

## 架构总览
后处理采用“一次离屏渲染 + 单次全屏采样”的方案：
- 模型内容先由 RTT 相机渲染到颜色与深度纹理。
- 后处理相机绘制全屏 Quad，使用单个片段着色器按位掩码依次应用已启用的效果。
- 所有效果共享同一套 Uniform 数组，避免多次 FBO 往返。

```mermaid
sequenceDiagram
participant UI as "PostProcessDock"
participant Mgr as "PostProcessManager"
participant Widget as "OSGWidget"
participant RTT as "RTT 相机"
participant FX as "全屏 Quad + 着色器"
UI->>Mgr : setEffectEnabled(e, on)
UI->>Mgr : setEffectParam0(e, v0)
UI->>Mgr : setEffectParam1(e, v1)
UI->>Widget : forcePostProcessRefresh()
Widget->>Widget : update()/requestRender()
Widget->>RTT : 渲染模型到颜色/深度纹理
Widget->>FX : 绘制全屏 Quad
FX-->>Widget : 输出最终画面
```

**图示来源**
- [PostProcessDock.cpp:171-202](file://src/ui/PostProcessDock.cpp#L171-L202)
- [PostProcessManager.cpp:369-472](file://src/render/PostProcessManager.cpp#L369-L472)
- [OSGWidget.cpp:231-262](file://src/render/OSGWidget.cpp#L231-L262)

## 详细组件分析

### PostProcessDock 界面与交互
- 界面分组：
  - 风格化：边缘检测、环境光遮蔽、泛光、水墨、油画、赛博朋克。
  - 色彩：灰度、棕褐色、去饱和、反色、冷色调、暖色调、高对比、色彩校正。
  - 镜头与胶片：胶片风格、色差、色彩分离、胶片颗粒、运动模糊、HDR 色调映射。
  - 视觉：夜视、热成像。
- 参数绑定：
  - 每个效果最多两个浮点参数，范围 0..1，UI 用 0..100 滑块映射。
  - 首次构建时写入默认值；语言切换时重建 UI 并从管理器读取当前值。
- 实时预览：
  - 开关切换时调用 forcePostProcessRefresh() 强制刷新。
  - 滑杆拖动时立即更新管理器参数，若该效果已启用则调用 update() 触发重绘。

```mermaid
flowchart TD
Start(["用户操作"]) --> Toggle{"切换开关?"}
Toggle --> |是| Enable["setEffectEnabled(e, on)"]
Enable --> Refresh["forcePostProcessRefresh()"]
Toggle --> |否| Slider{"拖动滑杆?"}
Slider --> |是| SetP["setEffectParamX(e, v)"]
SetP --> Update["update()"]
Slider --> |否| End(["结束"])
Refresh --> End
Update --> End
```

**图示来源**
- [PostProcessDock.cpp:171-202](file://src/ui/PostProcessDock.cpp#L171-L202)

**章节来源**
- [PostProcessDock.cpp:37-102](file://src/ui/PostProcessDock.cpp#L37-L102)
- [PostProcessDock.cpp:104-203](file://src/ui/PostProcessDock.cpp#L104-L203)

### PostProcessManager 管线与效果链
- 管线组成：
  - RTT 相机：镜像主相机视角，将模型内容渲染到颜色与深度纹理。
  - 全屏 Quad：覆盖整个屏幕，作为后处理输入源。
  - 单着色器：按位掩码 uEffectMask 决定哪些效果参与计算，参数通过 uParam0[22] 与 uParam1[22] 传入。
- 效果顺序：
  - 固定顺序：边缘检测 → SSAO → 泛光 → 灰度 → 棕褐 → 胶片风格 → 冷色调 → 暖色调 → 高对比 → 去饱和 → 反色 → 色差 → 色彩分离 → 赛博朋克 → 水墨 → 油画 → 夜视 → 热成像 → 胶片颗粒 → 色彩校正 → 运动模糊 → HDR 色调映射。
- 参数接口：
  - setEffectEnabled：更新位掩码 Uniform。
  - setEffectParam0/1：更新对应索引的 Uniform 元素。
- 生命周期：
  - setup：创建 RTT 相机、全屏 Quad、Program、Uniform，挂载到场景包装层，修改主相机 cull mask。
  - detach：恢复原 cull mask 与节点挂载关系，释放资源。
  - resize：更新纹理尺寸、viewport 与分辨率 uniform。
  - updateTime：同步主相机视图/投影矩阵、清空颜色，更新分辨率 uniform。

```mermaid
classDiagram
class PostProcessManager {
+setup(sceneWrapper, contentToRender, viewer, w, h) void
+detach(sceneWrapper) void
+resize(w, h) void
+updateTime(t) void
+setEffectEnabled(e, on) void
+setEffectParam0(e, v) void
+setEffectParam1(e, v) void
+isEffectEnabled(e) bool
+effectParam0(e) float
+effectParam1(e) float
+hasEnabledEffects() bool
-createColorTexture(w,h) Texture2D
-createDepthTexture(w,h) Texture2D
-createFullscreenQuad() Geode
-buildProgram() void
-updateEffectMaskUniform() void
-m_params : EffectParams[]
-m_uEffectMask : Uniform
-m_uParam0 : Uniform
-m_uParam1 : Uniform
-m_uResolution : Uniform
-m_uTime : Uniform
}
class EffectParams {
+enabled : bool
+param0 : float
+param1 : float
}
PostProcessManager --> EffectParams : "保存每个效果的状态"
```

**图示来源**
- [PostProcessManager.h:20-107](file://src/render/PostProcessManager.h#L20-L107)
- [PostProcessManager.cpp:261-285](file://src/render/PostProcessManager.cpp#L261-L285)
- [PostProcessManager.cpp:337-367](file://src/render/PostProcessManager.cpp#L337-L367)
- [PostProcessManager.cpp:369-472](file://src/render/PostProcessManager.cpp#L369-L472)
- [PostProcessManager.cpp:524-584](file://src/render/PostProcessManager.cpp#L524-L584)

**章节来源**
- [PostProcessManager.cpp:27-259](file://src/render/PostProcessManager.cpp#L27-L259)
- [PostProcessManager.cpp:369-472](file://src/render/PostProcessManager.cpp#L369-L472)
- [PostProcessManager.cpp:524-584](file://src/render/PostProcessManager.cpp#L524-L584)

### OSGWidget 集成与渲染调度
- 初始化：
  - 构造时创建 PreProcessManager 与 PostProcessManager。
  - initViewer 设置嵌入式 GraphicsWindow、双缓冲、多重采样、背景色、近远裁剪回调、相机操纵器、事件处理器。
- 后处理初始化：
  - ensurePostProcessInitialized 在场景数据设置、窗口尺寸变化、离屏模式切换时被调用，确保 RTT 链存在且正确挂载。
- 渲染调度：
  - requestRender 保证当前帧一定绘制，并确保渲染循环运行。
  - needsContinuousFrames 根据是否开启前/后处理效果、场景动画、显式连续渲染需求决定是否保持逐帧出图。
- 拾取与遮罩：
  - 排除后处理相机的全屏 Quad，避免射线被拦截；保留 RTT 相机以便模型内容可见。

```mermaid
sequenceDiagram
participant Widget as "OSGWidget"
participant Mgr as "PostProcessManager"
participant Viewer as "Viewer/Camera"
participant RTT as "RTT 相机"
participant FX as "全屏 Quad"
Widget->>Widget : setSceneData(node)
Widget->>Mgr : detach(旧链)
Widget->>Widget : 重建 sceneWrapper/content
Widget->>Mgr : ensurePostProcessInitialized()
Mgr->>Viewer : 设置 cull mask
Mgr->>RTT : 挂载内容并渲染到纹理
Mgr->>FX : 挂载 Quad 与 Program
Widget->>Widget : requestRender()/update()
Widget->>RTT : 每帧同步视图/投影
Widget->>FX : 每帧更新分辨率/时间
```

**图示来源**
- [OSGWidget.cpp:192-221](file://src/render/OSGWidget.cpp#L192-L221)
- [OSGWidget.cpp:231-262](file://src/render/OSGWidget.cpp#L231-L262)
- [OSGWidget.cpp:475-589](file://src/render/OSGWidget.cpp#L475-L589)
- [PostProcessManager.cpp:369-472](file://src/render/PostProcessManager.cpp#L369-L472)

**章节来源**
- [OSGWidget.h:34-367](file://src/render/OSGWidget.h#L34-L367)
- [OSGWidget.cpp:192-221](file://src/render/OSGWidget.cpp#L192-L221)
- [OSGWidget.cpp:231-262](file://src/render/OSGWidget.cpp#L231-L262)
- [OSGWidget.cpp:475-589](file://src/render/OSGWidget.cpp#L475-L589)

## 依赖关系分析
- UI 依赖：
  - PostProcessDock 依赖 PostProcessManager 的 Effect 枚举与参数接口，依赖 OSGWidget 的刷新接口。
- 渲染依赖：
  - PostProcessManager 依赖 OSG 的 Camera、Texture2D、Program、Uniform、Geode 等类型，内部使用常量掩码区分场景、RTT 相机、后处理相机与高亮叠加层。
- 宿主依赖：
  - OSGWidget 持有 PostProcessManager 实例，负责生命周期管理与渲染调度。

```mermaid
graph LR
Dock["PostProcessDock"] --> Mgr["PostProcessManager"]
Dock --> Widget["OSGWidget"]
Mgr --> OSG["OSG 管线对象"]
Widget --> Mgr
Widget --> Viewer["Viewer/Camera"]
```

**图示来源**
- [PostProcessDock.h:6-12](file://src/ui/PostProcessDock.h#L6-L12)
- [PostProcessManager.h:3-12](file://src/render/PostProcessManager.h#L3-L12)
- [OSGWidget.h:187-194](file://src/render/OSGWidget.h#L187-L194)

**章节来源**
- [PostProcessDock.h:1-47](file://src/ui/PostProcessDock.h#L1-L47)
- [PostProcessManager.h:1-107](file://src/render/PostProcessManager.h#L1-L107)
- [OSGWidget.h:1-367](file://src/render/OSGWidget.h#L1-L367)

## 性能考量
- 渲染路径优化：
  - 单着色器 + 位掩码：所有启用效果在同一 pass 内串行计算，避免额外 FBO 往返。
  - 全屏 Quad 关闭深度测试、混合与光照，减少状态切换开销。
- 纹理与分辨率：
  - 颜色纹理 RGBA8，线性过滤；深度纹理 DEPTH_COMPONENT24，最近邻过滤。
  - resize 时更新纹理尺寸与 viewport，并同步分辨率 uniform。
- 渲染循环：
  - 按需渲染：无动画且无特效时自动停表，降低功耗。
  - 有后处理效果时，needsContinuousFrames 返回 true，保持逐帧推进时间 uniform。
- 内存占用：
  - 仅两张中等分辨率纹理（颜色与深度），外加少量 Uniform 与几何体。
  - 析构时显式清理 Viewer、Camera、GraphicsContext 引用，避免进程退出阶段崩溃。

优化建议：
- 对复杂场景可考虑降低离屏纹理分辨率或使用多级采样。
- 谨慎组合高成本效果（如 SSAO、Bloom、MotionBlur），必要时仅在需要时启用。
- 利用 hasEnabledEffects 快速判断是否需要维持连续渲染。

**章节来源**
- [PostProcessManager.cpp:287-315](file://src/render/PostProcessManager.cpp#L287-L315)
- [PostProcessManager.cpp:337-367](file://src/render/PostProcessManager.cpp#L337-L367)
- [PostProcessManager.cpp:524-584](file://src/render/PostProcessManager.cpp#L524-L584)
- [OSGWidget.cpp:231-262](file://src/render/OSGWidget.cpp#L231-L262)
- [OSGWidget.cpp:291-308](file://src/render/OSGWidget.cpp#L291-L308)

## 故障排查指南
常见问题与定位方法：
- 开启滤镜后选中框消失：
  - 原因：RTT 相机必须同时渲染模型内容与高亮/线框叠加层。
  - 解决：确保 RTT 相机 cull mask 包含 kSceneMask | kHighlightMask。
- 全屏 Quad 绘制被丢弃并产生 GL 错误：
  - 原因：QOpenGLWidget 的渲染目标是 Qt 管理的 FBO，GL_BACK 无效。
  - 解决：后处理相机指定 draw buffer 为 COLOR_ATTACHMENT0_EXT。
- 窗口缩放后画面异常：
  - 原因：纹理尺寸与 viewport 未同步。
  - 解决：resize 时更新纹理、attach、viewport 与分辨率 uniform。
- 渲染卡死或掉帧：
  - 检查是否需要连续渲染（有后处理效果时应保持）。
  - 检查是否有过多高成本效果同时启用。
- 析构崩溃：
  - 确保析构时清理 Viewer、Camera、GraphicsContext 引用，并 detach 后处理链。

**章节来源**
- [PostProcessManager.cpp:13-24](file://src/render/PostProcessManager.cpp#L13-L24)
- [PostProcessManager.cpp:413-434](file://src/render/PostProcessManager.cpp#L413-L434)
- [PostProcessManager.cpp:524-546](file://src/render/PostProcessManager.cpp#L524-L546)
- [OSGWidget.cpp:360-389](file://src/render/OSGWidget.cpp#L360-L389)

## 结论
PostProcessDock 提供了直观的后处理参数调节界面，并通过 PostProcessManager 与 OSGWidget 紧密集成到渲染管线中。其“一次离屏 + 单次全屏采样”的设计在保证灵活性的同时兼顾了性能。通过合理的效果顺序控制、参数绑定与状态管理，用户可以在实时预览下精细调优视觉效果。结合按需渲染与性能优化策略，可在不同场景下获得良好的交互体验。

## 附录：效果配置建议与调优技巧
- 风格化类：
  - 边缘检测：阈值适中以避免过度噪声。
  - 环境光遮蔽：半径与强度配合，突出轮廓阴影。
  - 泛光：阈值下调、强度提升以获得明显辉光。
- 色彩类：
  - 灰度/棕褐色/去饱和：用于艺术风格或调试明暗分布。
  - 高对比：适度提升以增强层次。
  - 色彩校正：亮度与饱和度微调，注意不要过曝。
- 镜头与胶片类：
  - 胶片风格：轻微曲线调整增加质感。
  - 色差/色彩分离：小幅度即可，避免失真。
  - 胶片颗粒：低强度增加真实感。
  - 运动模糊：方向与步数平衡清晰度与动感。
  - HDR 色调映射：曝光控制整体亮度与动态范围。
- 视觉类：
  - 夜视/热成像：适合特定主题展示，强度不宜过高。

通用技巧：
- 优先启用必要效果，避免同时开启多个高成本滤镜。
- 在静态场景中关闭不必要的效果以降低功耗。
- 使用 hasEnabledEffects 判断是否需要维持连续渲染。
- 窗口缩放后务必重新同步分辨率与纹理尺寸。