#pragma once

#include <osg/Math>
#include <osg/Vec3d>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

// 测量用纯几何计算：不依赖 Qt/渲染状态，可直接单元测试。
// 长度/面积沿用模型自身单位（模型没有真实尺度信息，不擅自换算）。
namespace MeasureMath
{
inline double distance(const osg::Vec3d& a, const osg::Vec3d& b)
{
    return (b - a).length();
}

// 折线总长：相邻点距离累加（点数 < 2 时为 0）
inline double polylineLength(const std::vector<osg::Vec3d>& points)
{
    double total = 0.0;
    for (std::size_t i = 1; i < points.size(); ++i)
        total += distance(points[i - 1], points[i]);
    return total;
}

// 三点夹角（度），vertex 为顶点；任一条边退化为 0 长度时返回 0
inline double angleDegrees(const osg::Vec3d& a, const osg::Vec3d& vertex, const osg::Vec3d& c)
{
    const osg::Vec3d u = a - vertex;
    const osg::Vec3d v = c - vertex;
    const double lu = u.length();
    const double lv = v.length();
    if (!(lu > 0.0) || !(lv > 0.0))
        return 0.0;

    double cosTheta = (u * v) / (lu * lv);
    // 浮点误差可能让结果略微越界，acos 前必须夹紧
    cosTheta = std::max(-1.0, std::min(1.0, cosTheta));
    return std::acos(cosTheta) * 180.0 / osg::PI;
}

// 三维多边形面积：Newell 法累加出向量面积，其模长的一半即面积。
// 顶点顺/逆时针只改变法向方向，不改变面积大小；非平面多边形得到投影面积。
inline double polygonArea(const std::vector<osg::Vec3d>& points)
{
    if (points.size() < 3)
        return 0.0;

    osg::Vec3d normal(0.0, 0.0, 0.0);
    for (std::size_t i = 0; i < points.size(); ++i)
    {
        const osg::Vec3d& current = points[i];
        const osg::Vec3d& next = points[(i + 1) % points.size()];

        normal.x() += (current.y() - next.y()) * (current.z() + next.z());
        normal.y() += (current.z() - next.z()) * (current.x() + next.x());
        normal.z() += (current.x() - next.x()) * (current.y() + next.y());
    }
    return normal.length() * 0.5;
}

// 多边形形心（顶点平均），用于把面积文字放在图形中间
inline osg::Vec3d polygonCentroid(const std::vector<osg::Vec3d>& points)
{
    if (points.empty())
        return osg::Vec3d();

    osg::Vec3d sum(0.0, 0.0, 0.0);
    for (const osg::Vec3d& point : points)
        sum += point;
    return sum / static_cast<double>(points.size());
}
} // namespace MeasureMath
