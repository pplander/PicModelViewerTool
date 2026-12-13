#pragma once

#include <osg/Geometry>

#include <cstddef>

// 网格焊接 / 简化 / 法线重建的公共实现。
// 从 MeshPage 抽出，便于单测直接覆盖，不必构造 Qt 控件。
namespace MeshSimplify
{

struct WeldResult
{
    // false：几何含非三角形 primitive 或每顶点属性数组尺寸与顶点数不一致，
    // 此时几何未被修改（调用方应保留原 drawable）。
    bool supported = true;
    bool welded = false;
    std::size_t before = 0;
    std::size_t after = 0;
};

// 按（量化后的）位置合并重合顶点，并把所有每顶点属性数组（法线、各 UV
// 通道、颜色、雾坐标、顶点属性）按同一映射重排。
// 旧实现只重排 unit-0 UV，其余通道仍停留在旧长度；osgUtil::Simplifier 按
// 固定顺序读写各通道，尺寸不一致就会整体错位，贴图与颜色因此"全乱"。
// epsilon <= 0 时按包围盒对角线 * 1e-6 自动取值。
WeldResult weldGeometryVertices(osg::Geometry& geom, double epsilon = 0.0);

struct SimplifyOptions
{
    float ratio = 1.0f;                                  // 目标三角形比例 (0, 1)
    // 重建法线时的折痕角。取 PI 等于全平滑：同位置但分属不同面的顶点会被
    // 合成一条平均法线，90° 硬边被抹平、阴影成片发脏，因此默认 60°。
    double creaseAngleRadians = 1.0471975511965976;      // 60°
    bool rebuildNormals = true;                          // 是否按折痕角重建法线
    // 边折叠允许的最大点误差（相对包围盒对角线）。osgUtil::Simplifier 默认
    // 为 FLT_MAX，没有形状保护，小网格（立方体）会被直接塌成几个点。
    double maximumErrorRatio = 0.05;
    // 简化后包围盒对角线小于原值的该比例时判定为塌陷，回滚本次简化
    double minimumExtentRatio = 0.75;
};

struct SimplifyOutcome
{
    bool applied = false;
    bool rolledBack = false;    // 三角形网格，但简化结果触发塌陷保护
    bool supported = true;      // false：非三角形网格，未做任何修改
    std::size_t verticesBefore = 0;
    std::size_t verticesAfter = 0;
    std::size_t trianglesBefore = 0;
    std::size_t trianglesAfter = 0;
};

// 就地简化 geom（调用方负责传入深拷贝）。
// applied == false 时几何内容不可信，调用方必须丢弃它并保留原 drawable。
SimplifyOutcome simplifyGeometry(osg::Geometry& geom, const SimplifyOptions& options);

// 按折痕角重建每顶点法线；折痕处由 SmoothingVisitor 复制顶点保持硬边
void rebuildNormals(osg::Geometry& geom, double creaseAngleRadians);

// 统计三角形数量（TRIANGLES / STRIP / FAN）
std::size_t countTriangles(const osg::Geometry& geom);

} // namespace MeshSimplify
