# 前处理面板 (PreProcessDock)

<cite>
**本文档引用的文件**
- [PreProcessDock.h](file://src/ui/PreProcessDock.h)
- [PreProcessDock.cpp](file://src/ui/PreProcessDock.cpp)
- [PreProcessManager.h](file://src/render/PreProcessManager.h)
- [PreProcessManager.cpp](file://src/render/PreProcessManager.cpp)
- [PostProcessDock.h](file://src/ui/PostProcessDock.h)
- [PostProcessDock.cpp](file://src/ui/PostProcessDock.cpp)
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
10. [附录](#附录)

## 简介
本技术文档围绕“前处理面板”（PreProcessDock）展开，聚焦模型预处理功能的配置界面与渲染管线集成。文档覆盖以下主题：
- 模型炸开效果、缩放调整、坐标变换等参数的作用机制与可视化表现
- 参数验证规则、默认值设置、实时预览机制
- 与前处理管理器（PreProcessManager）的通信方式：参数传递、状态同步、错误处理
- 批量处理的配置思路与进度反馈建议
- 自定义预处理效果的扩展接口与开发指南
- 与渲染管道的集成方式及性能影响评估
- 常见使用场景的配置示例与最佳实践

## 项目结构
PreProcessDock 位于 UI 层，负责构建用户交互界面；PreProcessManager 位于渲染层，负责将用户配置转换为着色器 Uniform 并注入到场景图的状态集中。二者通过 OSGWidget 进行视图刷新联动。

```mermaid
graph TB
subgraph "UI 层"
PreProcessDock["PreProcessDock<br/>前处理面板"]
end
subgraph "渲染层"
PreProcessManager["PreProcessManager<br/>前处理管理器"]
OSGWidget["OSGWidget<br/>渲染窗口"]
end
PreProcessDock --> |"调用 setEffectEnabled / setEffectParam* / setEffectColor"| PreProcessManager
PreProcessDock --> |"ensurePreProcessInitialized / update"| OSGWidget
PreProcessManager --> |"attach/detach + syncUniforms"| OSGWidget
```

**图表来源**
- [PreProcessDock.cpp:18-56](file://src/ui/PreProcessDock.cpp#L18-L56)
- [PreProcessDock.cpp:240-386](file://src/ui/PreProcessDock.cpp#L240-L386)
- [PreProcessManager.cpp:525-602](file://src/render/PreProcessManager.cpp#L525-L602)
- [PreProcessManager.cpp:621-686](file://src/render/PreProcessManager.cpp#L621-L686)

**章节来源**
- [PreProcessDock.h:1-47](file://src/ui/PreProcessDock.h#L1-L47)
- [PreProcessDock.cpp:1-387](file://src/ui/PreProcessDock.cpp#L1-L387)
- [PreProcessManager.h:1-115](file://src/render/PreProcessManager.h#L1-L115)
- [PreProcessManager.cpp:1-687](file://src/render/PreProcessManager.cpp#L1-L687)

## 核心组件
- PreProcessDock：QDockWidget 派生类，提供分组化的效果开关、双参数滑杆、颜色选择器等控件，维护 EffectRow 数组以绑定每个效果的 UI 元素。
- PreProcessManager：管理所有预处理的 Effect 枚举、参数、颜色、时间、场景尺度、部件中心等信息，构建顶点/片段着色器程序，扫描场景图 StateSet 并注入 Uniform。
- OSGWidget：渲染窗口，负责确保预处理初始化并触发更新。

关键职责划分：
- UI 层只负责收集用户输入、调用管理器 API、触发视图更新
- 渲染层负责将参数映射为 Uniform，并在每帧更新时间

**章节来源**
- [PreProcessDock.h:13-46](file://src/ui/PreProcessDock.h#L13-L46)
- [PreProcessManager.h:10-114](file://src/render/PreProcessManager.h#L10-L114)

## 架构总览
PreProcessDock 与 PreProcessManager 之间采用“命令式”接口通信：UI 调用 setEffectEnabled/setEffectParam*/setEffectColor，管理器内部维护 EffectParams 数组，并通过 syncUniforms 将数据写入每个 StateSet 的 Uniform。

```mermaid
sequenceDiagram
participant User as "用户"
participant Dock as "PreProcessDock"
participant Manager as "PreProcessManager"
participant OSG as "OSGWidget"
User->>Dock : 勾选/拖动滑杆/选择颜色
Dock->>Manager : setEffectEnabled(e, on)
Dock->>Manager : setEffectParam0(e, v)
Dock->>Manager : setEffectParam1(e, v)
Dock->>Manager : setEffectColor(e, r,g,b)
Manager->>Manager : syncUniforms()
Dock->>OSG : ensurePreProcessInitialized()
Dock->>OSG : update()
OSG-->>User : 实时预览生效
```

**图表来源**
- [PreProcessDock.cpp:240-386](file://src/ui/PreProcessDock.cpp#L240-L386)
- [PreProcessManager.cpp:628-686](file://src/render/PreProcessManager.cpp#L628-L686)

## 详细组件分析

### 前处理面板（PreProcessDock）
- 界面组织：按“渲染风格”“材质特效”“环境氛围”“动画变形”“可视化诊断”分组，每组包含若干效果行。
- 效果行（EffectRow）：包含启用复选框、两个参数滑杆及其数值标签，可选颜色按钮。
- 特殊效果“Explode”（模型炸开）：
  - 支持“从中心”和“随机方向”两种模式
  - 进度条控制爆炸程度（0~1），Mode 由下拉框决定 param1 取值（0 或 1）
  - 首次构建时向管理器写入默认值（Progress=0，Mode=Center）
- 单选预览模式：启用某效果时自动禁用其他效果，避免多效果叠加导致视觉混乱
- 实时预览：每次参数变化立即调用 OSGWidget::update 触发重绘

```mermaid
flowchart TD
Start(["构建 UI"]) --> Groups["创建分组<br/>渲染风格/材质特效/环境/动画/可视化"]
Groups --> Rows["为每个效果添加一行<br/>Enable + Param0 + Param1 + Color(可选)"]
Rows --> Explode["特殊行：Explode<br/>Enable + Mode + Progress"]
Explode --> Init["首次构建写入默认值到管理器"]
Init --> Connect["连接信号槽：<br/>toggled/valueChanged/currentIndexChanged"]
Connect --> Update["调用管理器 API + OSGWidget.update"]
Update --> End(["完成"])
```

**图表来源**
- [PreProcessDock.cpp:72-238](file://src/ui/PreProcessDock.cpp#L72-L238)
- [PreProcessDock.cpp:240-386](file://src/ui/PreProcessDock.cpp#L240-L386)

**章节来源**
- [PreProcessDock.cpp:18-56](file://src/ui/PreProcessDock.cpp#L18-L56)
- [PreProcessDock.cpp:72-238](file://src/ui/PreProcessDock.cpp#L72-L238)
- [PreProcessDock.cpp:240-386](file://src/ui/PreProcessDock.cpp#L240-L386)

### 前处理管理器（PreProcessManager）
- 效果枚举（Effect）：涵盖渲染风格、材质特效、环境氛围、动画变形、可视化诊断、以及扩展的“Explode”
- 参数存储：EffectParams 保存 enabled、param0、param1、colorR/G/B
- 绑定结构（Binding）：为每个 StateSet 保存 effectMask0/1、param0/1、color、time、useBaseTex、baseTex、sceneScale、partCenter、sceneCenter
- 附加流程（attach）：
  - 计算场景尺度（基于包围球半径）
  - 遍历场景图收集 StateSet 与 Drawable 关联
  - 为每个 StateSet 注入 Program 与 Uniform
  - 若未找到 StateSet，则在根节点创建
- 同步流程（syncUniforms）：
  - 根据 m_params 生成 effectMask0/1
  - 填充 uParam0[64]、uParam1[64]、uColor[64]
  - 更新 time、sceneScale
- 时间更新（updateTime）：每帧更新 uTime

```mermaid
classDiagram
class PreProcessManager {
+attach(root)
+detach()
+updateTime(t)
+setEffectEnabled(e, on)
+setEffectParam0(e, v)
+setEffectParam1(e, v)
+setEffectColor(e, r, g, b)
+isEffectEnabled(e) bool
+effectParam0(e) float
+effectParam1(e) float
+hasEnabledEffects() bool
-buildProgram()
-syncUniforms()
-m_program : osg : : Program
-m_bindings : vector<Binding>
-m_params : array<EffectParams>
-m_time : float
-m_sceneScale : float
-m_attached : bool
-m_root : Group*
}
class EffectParams {
+enabled : bool
+param0 : float
+param1 : float
+colorR : float
+colorG : float
+colorB : float
}
class Binding {
+stateSet : StateSet*
+effectMask0 : Uniform*
+effectMask1 : Uniform*
+param0 : Uniform*
+param1 : Uniform*
+color : Uniform*
+time : Uniform*
+useBaseTex : Uniform*
+baseTex : Uniform*
+sceneScale : Uniform*
+partCenter : Uniform*
+sceneCenter : Uniform*
}
PreProcessManager --> EffectParams : "维护"
PreProcessManager --> Binding : "为每个 StateSet 创建"
```

**图表来源**
- [PreProcessManager.h:10-114](file://src/render/PreProcessManager.h#L10-L114)

**章节来源**
- [PreProcessManager.h:10-114](file://src/render/PreProcessManager.h#L10-L114)
- [PreProcessManager.cpp:515-602](file://src/render/PreProcessManager.cpp#L515-L602)
- [PreProcessManager.cpp:621-686](file://src/render/PreProcessManager.cpp#L621-L686)

### 着色器实现与视觉效果
- 顶点着色器：
  - 支持多种动画变形（顶点波动、旗帜飘动、水面波纹、电弧抖动、燃烧扰动、故障偏移）
  - 支持“Explode”：按子部件整体飞散，支持“从中心”和“随机方向”两种模式，位移距离受 sceneScale 控制
- 片段着色器：
  - 渲染风格：PhongEnhanced、CelShading、HalfLambert、AnisotropicSpecular、SubsurfaceScatter、RimLight、MatCap、Metalness、OutlineStroke、WireframeOverlay
  - 材质特效：XRay、Hologram、EnergyShield、Dissolve、Frozen、Lava、Camouflage、CrystalGlass
  - 环境氛围：DistanceFog、HeightFog、AtmosphericScatter、GroundFog
  - 动画变形（片段部分）：PulseBreathe、ScanLine、ElectricArc、BurnEffect、GlitchEffect
  - 可视化诊断：NormalVis、DepthVis、VertexColorVis、UVVis、FaceOrientation、HeightColor

```mermaid
flowchart TD
VS["顶点着色器"] --> EffectsVS["动画变形<br/>VertexWave/FlagWave/WaterRipple/ElectricArc/BurnEffect/GlitchEffect"]
EffectsVS --> ExplodeVS["Explode<br/>径向/随机方向"]
ExplodeVS --> FS["片段着色器"]
FS --> Style["渲染风格"]
FS --> Material["材质特效"]
FS --> Env["环境氛围"]
FS --> AnimFS["动画变形(片段)"]
FS --> Vis["可视化诊断"]
```

**图表来源**
- [PreProcessManager.cpp:14-130](file://src/render/PreProcessManager.cpp#L14-L130)
- [PreProcessManager.cpp:132-474](file://src/render/PreProcessManager.cpp#L132-L474)

**章节来源**
- [PreProcessManager.cpp:14-130](file://src/render/PreProcessManager.cpp#L14-L130)
- [PreProcessManager.cpp:132-474](file://src/render/PreProcessManager.cpp#L132-L474)

### 参数验证规则与默认值
- 参数范围：滑杆统一为 0~100，UI 层将其归一化为 0.0~1.0 后传入管理器
- 默认值：
  - 多数效果默认 param0=0.5f、param1=0.5f
  - 部分效果有特定默认值（如 Dissolve 的 Progress=0.0f）
  - Explode 默认 Progress=0.0f，Mode=Center（param1=0.0f）
- 颜色默认值：
  - 全局初始化为白色（1.0,1.0,1.0）
  - 各效果在构造时设置合理默认色（如 RimLight 白、OutlineStroke 黑、Hologram 青蓝等）
- 单选模式：启用某效果时自动禁用其他效果，保证预览清晰

**章节来源**
- [PreProcessDock.cpp:21-53](file://src/ui/PreProcessDock.cpp#L21-L53)
- [PreProcessDock.cpp:240-386](file://src/ui/PreProcessDock.cpp#L240-L386)

### 实时预览与视图更新
- 每次 UI 事件（勾选、滑杆、颜色选择、模式切换）都会：
  - 调用管理器对应 API 更新参数
  - 调用 OSGWidget::ensurePreProcessInitialized 确保预处理已注入
  - 调用 OSGWidget::update 触发重绘
- 语言切换时重建 UI，保持标题与菜单项文本一致

**章节来源**
- [PreProcessDock.cpp:58-70](file://src/ui/PreProcessDock.cpp#L58-L70)
- [PreProcessDock.cpp:187-218](file://src/ui/PreProcessDock.cpp#L187-L218)
- [PreProcessDock.cpp:324-386](file://src/ui/PreProcessDock.cpp#L324-L386)

### 与前处理管理器的通信机制
- 参数传递：
  - setEffectEnabled：更新 enabled 标志并同步 Uniform
  - setEffectParam0/1：更新参数并同步 Uniform
  - setEffectColor：更新颜色并同步 Uniform
- 状态同步：
  - syncUniforms 根据 m_params 生成 effectMask0/1，填充 uParam0/1 与 uColor 数组
  - 每帧 updateTime 更新 uTime
- 错误处理：
  - attach 中若无 StateSet，则创建根 StateSet 以保证注入成功
  - 若 StateSet 无纹理属性，则关闭 useBaseTex

**章节来源**
- [PreProcessManager.cpp:525-602](file://src/render/PreProcessManager.cpp#L525-L602)
- [PreProcessManager.cpp:621-686](file://src/render/PreProcessManager.cpp#L621-L686)

### 批量处理的配置方式与进度反馈
- 当前代码未直接提供批量处理 UI；可在上层（如主窗口或批处理对话框）循环调用 PreProcessManager 的 setEffectEnabled/setEffectParam*/setEffectColor，然后按需调用 OSGWidget::update 或 forcePostProcessRefresh 触发渲染
- 进度反馈建议：
  - 在批处理任务中维护一个计数器/百分比
  - 每处理 N 个文件或每批次完成后更新 UI 进度条
  - 结合日志输出关键步骤（如 attach/detach、syncUniforms 耗时）

[本节为概念性说明，不直接分析具体文件]

### 自定义预处理效果的扩展接口与开发指南
- 新增效果步骤：
  1. 在 PreProcessManager::Effect 枚举中添加新条目
  2. 在 PreProcessDock::buildUi 中为新效果添加一行（addEffectRow），指定名称、参数标签、默认值、是否带颜色
  3. 在 PreProcessManager 的顶点/片段着色器中实现该效果的逻辑（使用 uEffectMask0/1 与 uParam0/1、uColor）
  4. 在 PreProcessManager::syncUniforms 中确保新效果的参数被正确写入 Uniform
- 注意事项：
  - 确保 mask 位分配不与现有效果冲突（mask0 用于 0~31，mask1 用于 32~63）
  - 颜色默认值需在 PreProcessDock 构造时设置，或在 addEffectRow 中提供默认值
  - 若效果需要时间驱动，确保 updateTime 每帧更新 uTime

**章节来源**
- [PreProcessManager.h:12-57](file://src/render/PreProcessManager.h#L12-L57)
- [PreProcessDock.cpp:72-238](file://src/ui/PreProcessDock.cpp#L72-L238)
- [PreProcessManager.cpp:655-686](file://src/render/PreProcessManager.cpp#L655-L686)

### 与渲染管道的集成方式与性能影响评估
- 集成方式：
  - 通过 attach 将 Program 注入到每个 StateSet
  - 通过 syncUniforms 更新 Uniform，使 GPU 执行相应效果
  - 通过 OSGWidget::update 触发重绘
- 性能影响：
  - 效果越多，Uniform 更新与着色器分支越多，GPU 负载越高
  - 动画类效果（如 VertexWave、WaterRipple）涉及逐顶点计算，CPU 侧仅传参，GPU 侧开销较大
  - 环境氛围（雾效）与材质特效（如 Hologram、EnergyShield）在片段阶段计算较多
  - 建议：
    - 仅在需要时启用效果，避免同时开启过多复杂效果
    - 合理设置 sceneScale，避免过大的振幅导致不必要的计算
    - 对大规模场景，考虑分批次加载与渲染，减少一次性 attach 的开销

**章节来源**
- [PreProcessManager.cpp:525-602](file://src/render/PreProcessManager.cpp#L525-L602)
- [PreProcessManager.cpp:621-686](file://src/render/PreProcessManager.cpp#L621-L686)

## 依赖关系分析
PreProcessDock 依赖 PreProcessManager 与 OSGWidget；PreProcessManager 依赖 OSG 库（Program、Shader、StateSet、Uniform 等）。

```mermaid
graph LR
PreProcessDock["PreProcessDock"] --> PreProcessManager["PreProcessManager"]
PreProcessDock --> OSGWidget["OSGWidget"]
PreProcessManager --> OSG["OSG 库"]
```

**图表来源**
- [PreProcessDock.h:1-47](file://src/ui/PreProcessDock.h#L1-L47)
- [PreProcessManager.h:1-115](file://src/render/PreProcessManager.h#L1-L115)

**章节来源**
- [PreProcessDock.h:1-47](file://src/ui/PreProcessDock.h#L1-L47)
- [PreProcessManager.h:1-115](file://src/render/PreProcessManager.h#L1-L115)

## 性能考量
- 效果数量与复杂度直接影响渲染性能
- 动画类效果在顶点阶段计算较多，需注意场景规模
- 环境氛围与材质特效在片段阶段计算较多，注意透明度与混合开销
- 建议在调试时逐步启用效果，观察帧率变化，找到平衡点

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 现象：效果未生效
  - 检查是否启用了效果（isEffectEnabled）
  - 检查参数是否在有效范围内（0~1）
  - 确认 OSGWidget::ensurePreProcessInitialized 已被调用
- 现象：颜色未更新
  - 检查 setEffectColor 是否被调用
  - 确认 colorBtn 的信号槽已连接
- 现象：语言切换后 UI 异常
  - 检查 changeEvent 是否重建 UI 并重置 row 指针
- 现象：批量处理卡顿
  - 减少同时启用的效果数量
  - 分批调用 update，避免频繁重绘

**章节来源**
- [PreProcessDock.cpp:58-70](file://src/ui/PreProcessDock.cpp#L58-L70)
- [PreProcessDock.cpp:324-386](file://src/ui/PreProcessDock.cpp#L324-L386)

## 结论
PreProcessDock 提供了直观的前处理效果配置界面，通过 PreProcessManager 将用户输入高效地转化为 GPU 可执行的着色器 Uniform。其设计强调实时预览、单选预览模式与清晰的分组组织。对于扩展与性能优化，开发者应关注效果枚举、着色器实现与 Uniform 同步的细节，并结合场景规模合理配置效果。

[本节为总结，不直接分析具体文件]

## 附录
- 常见使用场景配置示例：
  - 卡通渲染：启用 CelShading，Steps=0.5，Outline=0.5
  - 金属质感：启用 Metalness，Metallic=0.5，Roughness=0.5，颜色设为深灰
  - 爆炸效果：启用 Explode，Mode=From Center，Progress=0.5
  - 环境氛围：启用 DistanceFog，Start=0.3，End=0.7，颜色设为淡蓝
- 最佳实践建议：
  - 优先启用必要效果，避免叠加过多复杂效果
  - 合理设置颜色默认值，提升视觉一致性
  - 在批处理中分批次更新 UI，避免阻塞主线程

[本节为概念性内容，不直接分析具体文件]