# 矢量加载器 (GdalVectorLoader)

<cite>
**本文引用的文件**   
- [src/loader/GdalVectorLoader.h](file://src/loader/GdalVectorLoader.h)
- [src/loader/GdalVectorLoader.cpp](file://src/loader/GdalVectorLoader.cpp)
- [src/core/GdalVectorData.h](file://src/core/GdalVectorData.h)
- [src/core/GdalInit.h](file://src/core/GdalInit.h)
- [src/core/GdalInit.cpp](file://src/core/GdalInit.cpp)
- [src/ui/VectorViewerWidget.h](file://src/ui/VectorViewerWidget.h)
- [src/ui/VectorViewerWidget.cpp](file://src/ui/VectorViewerWidget.cpp)
- [tests/tst_viewers.cpp](file://tests/tst_viewers.cpp)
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
本技术文档围绕 GdalVectorLoader 矢量数据加载器，系统性解析其基于 GDAL/OGR 的矢量数据源访问机制、OGR 库集成方式、支持的矢量格式与数据结构映射、几何类型处理逻辑、属性表读取、地理坐标系与空间参考系统（CRS）的处理、过滤与选择、样式化方案，以及大规模数据的渲染优化与交互响应调优策略。同时给出数据完整性检查、错误处理和兼容性测试的最佳实践建议。

## 项目结构
GdalVectorLoader 位于 loader 层，负责打开 GDAL 矢量数据集、遍历图层与要素、提取属性与几何，并将结果转换为内部数据结构 GdalVectorData。UI 层 VectorViewerWidget 消费该数据，完成坐标变换、拾取、缩放平移和绘制。

```mermaid
graph TB
A["应用调用<br/>load(filePath)"] --> B["GdalVectorLoader::load"]
B --> C["GDALOpenEx 打开矢量数据集"]
C --> D["遍历 OGRLayer"]
D --> E["extractAttributes 读取属性"]
D --> F["flattenGeometry 扁平化几何"]
F --> G["GdalFeature 集合"]
G --> H["GdalVectorData 汇总"]
H --> I["VectorViewerWidget::loadData"]
I --> J["世界坐标到屏幕坐标转换"]
J --> K["QPainter 绘制点/线/面"]
```

**图表来源**
- [src/loader/GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)
- [src/core/GdalVectorData.h:8-35](file://src/core/GdalVectorData.h#L8-L35)
- [src/ui/VectorViewerWidget.cpp:19-70](file://src/ui/VectorViewerWidget.cpp#L19-L70)

**章节来源**
- [src/loader/GdalVectorLoader.h:1-18](file://src/loader/GdalVectorLoader.h#L1-L18)
- [src/loader/GdalVectorLoader.cpp:1-287](file://src/loader/GdalVectorLoader.cpp#L1-L287)
- [src/core/GdalVectorData.h:1-36](file://src/core/GdalVectorData.h#L1-L36)
- [src/ui/VectorViewerWidget.h:1-43](file://src/ui/VectorViewerWidget.h#L1-L43)
- [src/ui/VectorViewerWidget.cpp:1-274](file://src/ui/VectorViewerWidget.cpp#L1-L274)

## 核心组件
- GdalVectorLoader：提供静态接口 load、supportedFormatsFilter、isVectorFile，封装 GDAL/OGR 的打开、遍历、属性提取与几何扁平化流程。
- GdalVectorData / GdalFeature：定义内存中的矢量数据模型，包含路径、格式、CRS、几何类型、边界框、要素列表等。
- GdalInit：进程级 GDAL 注册与清理，确保驱动可用并避免 DLL 卸载阶段的崩溃。
- VectorViewerWidget：基于 QPainter 的二维矢量查看器，实现视图变换、拾取、悬停/选中、缩放平移及绘制。

**章节来源**
- [src/loader/GdalVectorLoader.h:1-18](file://src/loader/GdalVectorLoader.h#L1-L18)
- [src/loader/GdalVectorLoader.cpp:1-287](file://src/loader/GdalVectorLoader.cpp#L1-L287)
- [src/core/GdalVectorData.h:1-36](file://src/core/GdalVectorData.h#L1-L36)
- [src/core/GdalInit.h:1-13](file://src/core/GdalInit.h#L1-L13)
- [src/core/GdalInit.cpp:1-20](file://src/core/GdalInit.cpp#L1-L20)
- [src/ui/VectorViewerWidget.h:1-43](file://src/ui/VectorViewerWidget.h#L1-L43)
- [src/ui/VectorViewerWidget.cpp:1-274](file://src/ui/VectorViewerWidget.cpp#L1-L274)

## 架构总览
整体数据流从文件到 UI 渲染的关键步骤如下：

```mermaid
sequenceDiagram
participant App as "应用"
participant Loader as "GdalVectorLoader"
participant GDAL as "GDAL/OGR"
participant Data as "GdalVectorData"
participant View as "VectorViewerWidget"
App->>Loader : load(filePath, errorMsg)
Loader->>GDAL : ensureGdalRegistered()
Loader->>GDAL : GDALOpenEx(VECTOR|READONLY)
GDAL-->>Loader : GDALDataset*
loop 遍历图层
Loader->>GDAL : GetLayer(i)
Loader->>GDAL : GetSpatialRef()/GetGeomType()
Loader->>GDAL : GetExtent()
Loader->>GDAL : ResetReading()
loop 遍历要素
Loader->>GDAL : GetNextFeature()
Loader->>Loader : extractAttributes(feat)
Loader->>Loader : flattenGeometry(geom)
Loader->>Data : append(GdalFeature)
end
end
Loader-->>App : unique_ptr<GdalVectorData>
App->>View : loadData(&data)
View->>View : resetView()/worldToScreen()
View->>View : paintEvent() 绘制点/线/面
```

**图表来源**
- [src/loader/GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)
- [src/ui/VectorViewerWidget.cpp:19-70](file://src/ui/VectorViewerWidget.cpp#L19-L70)
- [src/ui/VectorViewerWidget.cpp:134-200](file://src/ui/VectorViewerWidget.cpp#L134-L200)

## 详细组件分析

### GdalVectorLoader：GDAL/OGR 集成与数据载入
- 支持格式与扩展名
  - 通过内置扩展名集合判断是否为矢量文件，并提供文件选择过滤器字符串。
  - 支持的扩展包括 Shapefile、GeoJSON、KML/KMZ、GPX、GML、GeoPackage、SQLite、DBF、MapInfo TAB/MIF 等。
- 打开数据集与图层元信息
  - 使用 GDALOpenEx 以只读矢量模式打开数据集，获取驱动名称、图层数量、CRS（WKT）、几何类型、要素计数与边界框。
- 属性表读取
  - 对每个 OGRFeature，遍历字段定义，将字段名与值转为 QString；未设置或为空的字段标记为占位符。
- 几何扁平化
  - 将 OGRGeometry 递归扁平化为 GdalFeature：
    - 点：记录 isPoint 与 QPointF。
    - 线：记录 isLine 与 rings[0] 作为折线。
    - 多段线/多点/多面：递归展开为多个 GdalFeature。
    - 面：外环与内环分别加入 rings。
    - 几何集合：递归展开。
  - 限制最大特征数，超过时设置 truncated 标志。
- 边界框计算
  - 先尝试 layer 级别 extent，再结合每个要素 envelope 更新全局 minX/minY/maxX/maxY。
- 资源释放
  - 关闭 GDALDataset，返回 unique_ptr<GdalVectorData>。

```mermaid
flowchart TD
Start(["开始"]) --> Open["GDALOpenEx 打开矢量数据集"]
Open --> CheckDS{"数据集有效?"}
CheckDS --> |否| Err["返回错误消息并结束"]
CheckDS --> |是| Init["初始化 GdalVectorData"]
Init --> LoopLayers["遍历图层"]
LoopLayers --> Meta["读取 CRS/几何类型/extent/featureCount"]
Meta --> Reset["ResetReading"]
Reset --> LoopFeats["遍历要素"]
LoopFeats --> Attrs["extractAttributes"]
Attrs --> Flatten["flattenGeometry"]
Flatten --> UpdateBBox["更新边界框"]
UpdateBBox --> NextFeat{"还有要素?"}
NextFeat --> |是| LoopFeats
NextFeat --> |否| NextLayer{"还有图层?"}
NextLayer --> |是| LoopLayers
NextLayer --> |否| Close["关闭数据集并返回数据"]
```

**图表来源**
- [src/loader/GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)

**章节来源**
- [src/loader/GdalVectorLoader.cpp:7-27](file://src/loader/GdalVectorLoader.cpp#L7-L27)
- [src/loader/GdalVectorLoader.cpp:29-52](file://src/loader/GdalVectorLoader.cpp#L29-L52)
- [src/loader/GdalVectorLoader.cpp:54-173](file://src/loader/GdalVectorLoader.cpp#L54-L173)
- [src/loader/GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)

### 数据结构映射：GdalVectorData 与 GdalFeature
- GdalFeature
  - rings：用于存储多边形的内外环，或单条线的折线。
  - isPoint/isLine：标识几何类型。
  - point：点几何坐标。
  - fid/layerName/geometryType：要素 ID、图层名、几何类型名称。
  - attributes：键值对形式的属性表。
- GdalVectorData
  - filePath/format/crs/geomType：文件路径、驱动格式、CRS（WKT）、几何类型。
  - featureCount/displayedCount/truncated/layerCount：统计与截断标志。
  - minX/minY/maxX/maxY：全局边界框。
  - features：扁平化后的要素集合。

```mermaid
classDiagram
class GdalFeature {
+rings : QVector<QPolygonF>
+isPoint : bool
+point : QPointF
+isLine : bool
+fid : qlonglong
+layerName : QString
+geometryType : QString
+attributes : QVector<QPair<QString,QString>>
}
class GdalVectorData {
+filePath : QString
+format : QString
+crs : QString
+geomType : QString
+featureCount : int
+displayedCount : int
+truncated : bool
+layerCount : int
+minX : double
+minY : double
+maxX : double
+maxY : double
+features : QVector<GdalFeature>
+isValid() bool
}
GdalVectorData "1" o--> "*" GdalFeature : "包含"
```

**图表来源**
- [src/core/GdalVectorData.h:8-35](file://src/core/GdalVectorData.h#L8-L35)

**章节来源**
- [src/core/GdalVectorData.h:1-36](file://src/core/GdalVectorData.h#L1-L36)

### 几何类型处理与属性读取
- 几何类型
  - 点：wkbPoint → isPoint=true，point=坐标。
  - 多点：wkbMultiPoint → 递归展开为多个点。
  - 线：wkbLineString → isLine=true，rings[0]=折线。
  - 多段线：wkbMultiLineString → 递归展开为多条线。
  - 面：wkbPolygon → 外环+内环写入 rings。
  - 多面：wkbMultiPolygon → 递归展开为多个面。
  - 几何集合：wkbGeometryCollection → 递归展开。
- 属性读取
  - 遍历字段定义，读取字段名与字符串值；空值用占位符表示。

```mermaid
flowchart TD
In["OGRGeometry* geom"] --> Type{"wkbFlatten(geom->getGeometryType())"}
Type --> |wkbPoint| Pt["创建 GdalFeature<br/>isPoint=true<br/>point=坐标"]
Type --> |wkbMultiPoint| MP["递归展开子几何"]
Type --> |wkbLineString| LS["创建 GdalFeature<br/>isLine=true<br/>rings[0]=折线"]
Type --> |wkbMultiLineString| MLS["递归展开子几何"]
Type --> |wkbPolygon| Poly["创建 GdalFeature<br/>外环+内环→rings"]
Type --> |wkbMultiPolygon| MPoly["递归展开子几何"]
Type --> |wkbGeometryCollection| GC["递归展开子几何"]
Type --> |其他| Skip["跳过"]
```

**图表来源**
- [src/loader/GdalVectorLoader.cpp:54-173](file://src/loader/GdalVectorLoader.cpp#L54-L173)

**章节来源**
- [src/loader/GdalVectorLoader.cpp:29-52](file://src/loader/GdalVectorLoader.cpp#L29-L52)
- [src/loader/GdalVectorLoader.cpp:54-173](file://src/loader/GdalVectorLoader.cpp#L54-L173)

### 地理坐标系与空间参考系统（CRS）
- CRS 获取
  - 从第一个图层的 OGRSpatialReference 导出 WKT 字符串并保存至 data.crs。
- 坐标投影与转换
  - 当前实现仅记录 WKT，未进行显式投影转换；如需在显示前统一投影，应在加载后根据目标坐标系进行转换后再传入 VectorViewerWidget。
- 边界框
  - 使用 layer extent 与要素 envelope 合并得到全局 minX/minY/maxX/maxY，供视图初始缩放与居中。

**章节来源**
- [src/loader/GdalVectorLoader.cpp:208-218](file://src/loader/GdalVectorLoader.cpp#L208-L218)
- [src/loader/GdalVectorLoader.cpp:228-240](file://src/loader/GdalVectorLoader.cpp#L228-L240)
- [src/loader/GdalVectorLoader.cpp:251-262](file://src/loader/GdalVectorLoader.cpp#L251-L262)

### 过滤、选择与样式化
- 过滤与选择
  - 加载阶段不执行 SQL 过滤；可在 UI 层按 geometryType、layerName、属性键值进行筛选，减少 features 列表。
  - VectorViewerWidget 提供 hitTest 拾取，支持点/线/面的鼠标命中检测，并触发 featureHovered/featureSelected 信号。
- 样式化
  - 根据 isPoint/isLine 与 geometryType 设置不同颜色与线宽；悬停与选中状态切换高亮色。
  - 多边形使用填充与描边，折线使用线条绘制。

```mermaid
sequenceDiagram
participant View as "VectorViewerWidget"
participant Data as "GdalVectorData"
View->>View : mouseMoveEvent()
View->>View : hitTest(screenPos)
alt 命中点
View->>View : 更新 m_hoveredIndex/m_selectedIndex
View-->>View : emit featureHovered/featureSelected
else 未命中
View->>View : 重置悬停/选中索引
end
View->>View : paintEvent()
View->>Data : 遍历 features
View->>View : worldRingToScreen() 绘制
```

**图表来源**
- [src/ui/VectorViewerWidget.cpp:72-125](file://src/ui/VectorViewerWidget.cpp#L72-L125)
- [src/ui/VectorViewerWidget.cpp:134-200](file://src/ui/VectorViewerWidget.cpp#L134-L200)
- [src/ui/VectorViewerWidget.cpp:202-260](file://src/ui/VectorViewerWidget.cpp#L202-L260)

**章节来源**
- [src/ui/VectorViewerWidget.h:1-43](file://src/ui/VectorViewerWidget.h#L1-L43)
- [src/ui/VectorViewerWidget.cpp:72-125](file://src/ui/VectorViewerWidget.cpp#L72-L125)
- [src/ui/VectorViewerWidget.cpp:134-200](file://src/ui/VectorViewerWidget.cpp#L134-L200)
- [src/ui/VectorViewerWidget.cpp:202-260](file://src/ui/VectorViewerWidget.cpp#L202-L260)

### 大规模矢量数据渲染优化与交互响应调优
- 加载侧优化
  - MAX_FEATURES 限制（默认 50000），超出时设置 truncated 标志，避免一次性载入过多要素。
  - 优先使用 layer extent 快速估算边界框，减少不必要的 envelope 计算开销。
- 渲染侧优化
  - 使用 QPolygonF 与 QPainterPath 批量绘制，减少重复构造开销。
  - 仅在必要时重建 path，利用缓存的 rings 与屏幕坐标转换。
- 交互响应
  - hitTest 自后向前遍历，命中即返回，降低平均复杂度。
  - 悬停/选中状态变更才触发 update，避免频繁重绘。
- 建议
  - 对超大文件可引入分块加载或 LOD（细节层次）策略，按视口范围动态加载。
  - 对复杂多边形可简化顶点（如 Douglas-Peucker）以降低绘制成本。
  - 对属性查询密集场景，可建立属性索引（如哈希表）加速筛选。

**章节来源**
- [src/loader/GdalVectorLoader.cpp:199-200](file://src/loader/GdalVectorLoader.cpp#L199-L200)
- [src/loader/GdalVectorLoader.cpp:228-240](file://src/loader/GdalVectorLoader.cpp#L228-L240)
- [src/ui/VectorViewerWidget.cpp:72-125](file://src/ui/VectorViewerWidget.cpp#L72-L125)
- [src/ui/VectorViewerWidget.cpp:134-200](file://src/ui/VectorViewerWidget.cpp#L134-L200)

### 数据完整性检查、错误处理与兼容性测试
- 数据完整性
  - isValid() 基于 featureCount >= 0 判断；truncated 提示显示数据被裁剪。
  - 若 dataset 为空或无有效图层，应视为无效输入。
- 错误处理
  - GDALOpenEx 失败时返回错误消息并置空数据指针。
  - 属性为空时使用占位符，避免 UI 显示异常。
- 兼容性测试
  - 单元测试中构造最小 GdalVectorData 与 GdalFeature，验证 VectorViewerWidget 能正确绘制与上报悬停事件。

```mermaid
flowchart TD
Load["加载数据"] --> Valid{"isValid() ?"}
Valid --> |否| Report["报告无效数据"]
Valid --> |是| Trunc{"truncated ?"}
Trunc --> |是| Warn["提示数据被裁剪"]
Trunc --> |否| Ready["准备渲染"]
Ready --> Test["运行 UI 测试"]
Test --> Pass{"绘制与拾取正常?"}
Pass --> |否| Debug["调试坐标/边界框/属性"]
Pass --> |是| Done["完成"]
```

**图表来源**
- [src/core/GdalVectorData.h:34-35](file://src/core/GdalVectorData.h#L34-L35)
- [src/loader/GdalVectorLoader.cpp:185-189](file://src/loader/GdalVectorLoader.cpp#L185-L189)
- [tests/tst_viewers.cpp:102-142](file://tests/tst_viewers.cpp#L102-L142)

**章节来源**
- [src/core/GdalVectorData.h:34-35](file://src/core/GdalVectorData.h#L34-L35)
- [src/loader/GdalVectorLoader.cpp:185-189](file://src/loader/GdalVectorLoader.cpp#L185-L189)
- [tests/tst_viewers.cpp:102-142](file://tests/tst_viewers.cpp#L102-L142)

## 依赖关系分析
- 模块耦合
  - GdalVectorLoader 依赖 core/GdalInit 进行 GDAL 注册与清理。
  - GdalVectorLoader 输出 GdalVectorData，UI 层 VectorViewerWidget 消费该数据。
- 外部依赖
  - GDAL/OGR：矢量数据源访问与几何/属性操作。
  - Qt：QString/QSet/QVector/QPointF/QPolygonF/QPainter 等。

```mermaid
graph TB
L["GdalVectorLoader"] --> I["GdalInit"]
L --> D["GdalVectorData"]
D --> V["VectorViewerWidget"]
L --> GDAL["GDAL/OGR"]
V --> Qt["Qt GUI"]
```

**图表来源**
- [src/loader/GdalVectorLoader.cpp:1-6](file://src/loader/GdalVectorLoader.cpp#L1-L6)
- [src/core/GdalInit.cpp:1-20](file://src/core/GdalInit.cpp#L1-L20)
- [src/core/GdalVectorData.h:1-36](file://src/core/GdalVectorData.h#L1-L36)
- [src/ui/VectorViewerWidget.cpp:1-10](file://src/ui/VectorViewerWidget.cpp#L1-L10)

**章节来源**
- [src/loader/GdalVectorLoader.cpp:1-6](file://src/loader/GdalVectorLoader.cpp#L1-L6)
- [src/core/GdalInit.cpp:1-20](file://src/core/GdalInit.cpp#L1-L20)
- [src/core/GdalVectorData.h:1-36](file://src/core/GdalVectorData.h#L1-L36)
- [src/ui/VectorViewerWidget.cpp:1-10](file://src/ui/VectorViewerWidget.cpp#L1-L10)

## 性能考量
- 加载阶段
  - 控制 MAX_FEATURES，避免内存与 CPU 压力过大。
  - 使用 layer extent 快速估算边界框，减少逐要素 envelope 计算。
- 渲染阶段
  - 使用 QPainterPath 批量绘制，减少多次 drawPolygon/drawLine 的开销。
  - 仅在状态变化时触发 update，避免每帧重绘。
- 交互阶段
  - hitTest 自后向前遍历，命中即返回，降低平均时间复杂度。
  - 对复杂几何可考虑简化顶点或分块渲染。
- 建议
  - 对超大文件采用分块/LOD 策略，按视口范围增量加载。
  - 对属性查询密集场景，构建属性索引以提升筛选效率。

[本节为通用指导，不直接分析具体文件]

## 故障排查指南
- 无法打开文件
  - 检查 ensureGdalRegistered 是否已调用，确认 GDAL 驱动已注册。
  - 检查 filePath 是否正确且具备只读权限。
- 数据为空或无效
  - 检查 isValid() 与 featureCount；确认图层存在且含要素。
  - 检查 truncated 标志，确认是否因 MAX_FEATURES 限制导致数据被裁剪。
- 坐标与显示异常
  - 检查 CRS 是否为空或不符合预期；必要时在加载后进行投影转换。
  - 检查 minX/minY/maxX/maxY 是否合理，确保 resetView 能正确缩放与居中。
- 拾取与悬停失效
  - 检查 hitTest 阈值与坐标变换 worldToScreen/screenToWorld 是否正确。
  - 确认 features 非空且 rings/point 数据完整。

**章节来源**
- [src/core/GdalInit.cpp:5-13](file://src/core/GdalInit.cpp#L5-L13)
- [src/loader/GdalVectorLoader.cpp:179-189](file://src/loader/GdalVectorLoader.cpp#L179-L189)
- [src/loader/GdalVectorLoader.cpp:199-200](file://src/loader/GdalVectorLoader.cpp#L199-L200)
- [src/ui/VectorViewerWidget.cpp:54-70](file://src/ui/VectorViewerWidget.cpp#L54-L70)
- [src/ui/VectorViewerWidget.cpp:72-125](file://src/ui/VectorViewerWidget.cpp#L72-L125)

## 结论
GdalVectorLoader 通过 GDAL/OGR 高效访问多种矢量格式，将几何与属性扁平化为统一的 GdalVectorData 模型，配合 VectorViewerWidget 完成坐标变换、拾取与绘制。当前实现注重稳定性与易用性，提供了基础的性能保护（MAX_FEATURES）与错误处理。对于大规模数据，建议在加载与渲染两端进一步优化（分块/LOD、几何简化、属性索引），并在需要时增加投影转换与更精细的过滤策略。

[本节为总结性内容，不直接分析具体文件]

## 附录
- 支持的矢量格式扩展名
  - shp、geojson、json、kml、kmz、gpx、gml、gpkg、sqlite、db、tab、mif、mid
- 关键 API 路径
  - 加载入口：[src/loader/GdalVectorLoader.cpp:175-286](file://src/loader/GdalVectorLoader.cpp#L175-L286)
  - 属性读取：[src/loader/GdalVectorLoader.cpp:29-52](file://src/loader/GdalVectorLoader.cpp#L29-L52)
  - 几何扁平化：[src/loader/GdalVectorLoader.cpp:54-173](file://src/loader/GdalVectorLoader.cpp#L54-L173)
  - 数据结构定义：[src/core/GdalVectorData.h:8-35](file://src/core/GdalVectorData.h#L8-L35)
  - 视图变换与绘制：[src/ui/VectorViewerWidget.cpp:19-70](file://src/ui/VectorViewerWidget.cpp#L19-L70), [src/ui/VectorViewerWidget.cpp:134-200](file://src/ui/VectorViewerWidget.cpp#L134-L200)
  - 拾取与交互：[src/ui/VectorViewerWidget.cpp:72-125](file://src/ui/VectorViewerWidget.cpp#L72-L125), [src/ui/VectorViewerWidget.cpp:202-260](file://src/ui/VectorViewerWidget.cpp#L202-L260)
  - 单元测试示例：[tests/tst_viewers.cpp:102-142](file://tests/tst_viewers.cpp#L102-L142)