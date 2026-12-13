#include "render/MeshSimplify.h"

#include <osg/Array>
#include <osg/Geode>
#include <osg/PrimitiveSet>

#include <osgUtil/Simplifier>
#include <osgUtil/SmoothingVisitor>

#include <cmath>
#include <map>
#include <tuple>
#include <utility>
#include <vector>

namespace
{

bool hasOnlyTrianglePrimitives(const osg::Geometry& geom)
{
    for (unsigned i = 0; i < geom.getNumPrimitiveSets(); ++i)
    {
        const osg::PrimitiveSet* ps = geom.getPrimitiveSet(i);
        if (!ps || ps->getNumIndices() == 0) continue;
        const GLenum mode = ps->getMode();
        if (mode != osg::PrimitiveSet::TRIANGLES &&
            mode != osg::PrimitiveSet::TRIANGLE_STRIP &&
            mode != osg::PrimitiveSet::TRIANGLE_FAN)
            return false;
    }
    return true;
}

// 遍历几何中的全部三角形（顶点索引三元组，保持原绕序）。
// 关键：osg::DrawArrayLengths 的每个 length 是一段独立的 strip/fan
// （绘制时逐段 glDrawArrays，index(pos) 只是 _first+pos），必须分段
// 展开重算奇偶；若跨段连成一条，会凭空生成原模型不存在的三角形，
// 这正是“简化后模型面都是乱的”的直接来源之一。
template <typename Fn>
void forEachTriangle(const osg::Geometry& geom, Fn&& fn)
{
    // 不叫 emit：Qt 把它定义成空宏，一旦本文件以后引入 Qt 头就会编译失败
    const auto emitRange = [&fn](const osg::PrimitiveSet& ps, GLenum mode, unsigned base, unsigned len) {
        switch (mode)
        {
        case osg::PrimitiveSet::TRIANGLES:
            for (unsigned i = 0; i + 2 < len; i += 3)
                fn(ps.index(base + i), ps.index(base + i + 1), ps.index(base + i + 2));
            break;
        case osg::PrimitiveSet::TRIANGLE_STRIP:
            for (unsigned i = 0; i + 2 < len; ++i)
            {
                unsigned a = ps.index(base + i);
                unsigned b = ps.index(base + i + 1);
                unsigned c = ps.index(base + i + 2);
                if (i & 1u) std::swap(a, b);
                fn(a, b, c);
            }
            break;
        case osg::PrimitiveSet::TRIANGLE_FAN:
            if (len >= 3)
            {
                const unsigned hub = ps.index(base);
                for (unsigned i = 1; i + 1 < len; ++i)
                    fn(hub, ps.index(base + i), ps.index(base + i + 1));
            }
            break;
        default:
            break;
        }
    };

    for (unsigned p = 0; p < geom.getNumPrimitiveSets(); ++p)
    {
        const osg::PrimitiveSet* ps = geom.getPrimitiveSet(p);
        if (!ps || ps->getNumIndices() == 0) continue;
        const GLenum mode = ps->getMode();
        if (const auto* lengths = dynamic_cast<const osg::DrawArrayLengths*>(ps))
        {
            unsigned base = 0;
            for (GLsizei len : *lengths)
            {
                if (len > 0) emitRange(*ps, mode, base, static_cast<unsigned>(len));
                base += static_cast<unsigned>(len > 0 ? len : 0);
            }
        }
        else
        {
            emitRange(*ps, mode, 0, ps->getNumIndices());
        }
    }
}

osg::BoundingBox vertexBounds(const osg::Geometry& geom)
{
    osg::BoundingBox bb;
    const auto* vertices = dynamic_cast<const osg::Vec3Array*>(geom.getVertexArray());
    if (!vertices) return bb;
    for (const auto& v : *vertices) bb.expandBy(v);
    return bb;
}

double boundsDiagonal(const osg::BoundingBox& bb)
{
    if (!bb.valid()) return 0.0;
    const double dx = static_cast<double>(bb.xMax()) - static_cast<double>(bb.xMin());
    const double dy = static_cast<double>(bb.yMax()) - static_cast<double>(bb.yMin());
    const double dz = static_cast<double>(bb.zMax()) - static_cast<double>(bb.zMin());
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// CompactArrayVisitor 能原地重排的数组类型；其它类型（Quat / 64 位索引等）
// 不具备对应 apply 重载，一律当作不支持，避免压缩后长度不一致。
bool isCompactableArray(const osg::Array& array)
{
    switch (array.getType())
    {
    case osg::Array::ByteArrayType:
    case osg::Array::ShortArrayType:
    case osg::Array::IntArrayType:
    case osg::Array::UByteArrayType:
    case osg::Array::UShortArrayType:
    case osg::Array::UIntArrayType:
    case osg::Array::FloatArrayType:
    case osg::Array::DoubleArrayType:
    case osg::Array::Vec2bArrayType:
    case osg::Array::Vec3bArrayType:
    case osg::Array::Vec4bArrayType:
    case osg::Array::Vec2sArrayType:
    case osg::Array::Vec3sArrayType:
    case osg::Array::Vec4sArrayType:
    case osg::Array::Vec2iArrayType:
    case osg::Array::Vec3iArrayType:
    case osg::Array::Vec4iArrayType:
    case osg::Array::Vec2ubArrayType:
    case osg::Array::Vec3ubArrayType:
    case osg::Array::Vec4ubArrayType:
    case osg::Array::Vec2usArrayType:
    case osg::Array::Vec3usArrayType:
    case osg::Array::Vec4usArrayType:
    case osg::Array::Vec2uiArrayType:
    case osg::Array::Vec3uiArrayType:
    case osg::Array::Vec4uiArrayType:
    case osg::Array::Vec2ArrayType:
    case osg::Array::Vec3ArrayType:
    case osg::Array::Vec4ArrayType:
    case osg::Array::Vec2dArrayType:
    case osg::Array::Vec3dArrayType:
    case osg::Array::Vec4dArrayType:
    case osg::Array::MatrixArrayType:
    case osg::Array::MatrixdArrayType:
        return true;
    default:
        return false;
    }
}

// 需要随顶点一起重排的属性数组：法线、颜色、雾坐标、顶点属性。
// BIND_PER_VERTEX 但尺寸不符时视为数据已损坏，整体放弃（不改动几何）；
// BIND_UNDEFINED 只在尺寸与顶点数一致时才当作每顶点属性。
void collectPerVertexArrays(osg::Geometry& geom, std::size_t vertexCount,
                            std::vector<osg::Array*>& out, bool& supported)
{
    const auto push = [&](osg::Array* array) {
        if (!array) return;
        const osg::Array::Binding binding = array->getBinding();
        if (binding == osg::Array::BIND_PER_VERTEX)
        {
            if (static_cast<std::size_t>(array->getNumElements()) != vertexCount ||
                !isCompactableArray(*array))
                supported = false;
            else
                out.push_back(array);
        }
        else if (binding == osg::Array::BIND_UNDEFINED &&
                 static_cast<std::size_t>(array->getNumElements()) == vertexCount &&
                 isCompactableArray(*array))
        {
            out.push_back(array);
        }
    };

    push(geom.getNormalArray());
    push(geom.getColorArray());
    push(geom.getSecondaryColorArray());
    push(geom.getFogCoordArray());
    for (unsigned i = 0; i < geom.getNumVertexAttribArrays(); ++i)
        push(geom.getVertexAttribArray(i));
}

// 按「保留的下标列表」原地压缩一个属性数组。
// firstOld 严格递增，因此可以就地前移而不会覆盖尚未读取的元素。
class CompactArrayVisitor : public osg::ArrayVisitor
{
public:
    explicit CompactArrayVisitor(const std::vector<unsigned>& firstOld)
        : m_firstOld(firstOld) {}

    template <class ARRAY>
    void compact(ARRAY& array)
    {
        for (std::size_t i = 0; i < m_firstOld.size(); ++i)
        {
            if (i != m_firstOld[i]) array[i] = array[m_firstOld[i]];
        }
        array.resize(static_cast<unsigned>(m_firstOld.size()));
        array.dirty();
    }

#define MV_COMPACT_ARRAY(TYPE) void apply(osg::TYPE& a) override { compact(a); }

    MV_COMPACT_ARRAY(ByteArray)
    MV_COMPACT_ARRAY(ShortArray)
    MV_COMPACT_ARRAY(IntArray)
    MV_COMPACT_ARRAY(UByteArray)
    MV_COMPACT_ARRAY(UShortArray)
    MV_COMPACT_ARRAY(UIntArray)
    MV_COMPACT_ARRAY(FloatArray)
    MV_COMPACT_ARRAY(DoubleArray)
    MV_COMPACT_ARRAY(Vec2bArray)
    MV_COMPACT_ARRAY(Vec3bArray)
    MV_COMPACT_ARRAY(Vec4bArray)
    MV_COMPACT_ARRAY(Vec2sArray)
    MV_COMPACT_ARRAY(Vec3sArray)
    MV_COMPACT_ARRAY(Vec4sArray)
    MV_COMPACT_ARRAY(Vec2iArray)
    MV_COMPACT_ARRAY(Vec3iArray)
    MV_COMPACT_ARRAY(Vec4iArray)
    MV_COMPACT_ARRAY(Vec2ubArray)
    MV_COMPACT_ARRAY(Vec3ubArray)
    MV_COMPACT_ARRAY(Vec4ubArray)
    MV_COMPACT_ARRAY(Vec2usArray)
    MV_COMPACT_ARRAY(Vec3usArray)
    MV_COMPACT_ARRAY(Vec4usArray)
    MV_COMPACT_ARRAY(Vec2uiArray)
    MV_COMPACT_ARRAY(Vec3uiArray)
    MV_COMPACT_ARRAY(Vec4uiArray)
    MV_COMPACT_ARRAY(Vec2Array)
    MV_COMPACT_ARRAY(Vec3Array)
    MV_COMPACT_ARRAY(Vec4Array)
    MV_COMPACT_ARRAY(Vec2dArray)
    MV_COMPACT_ARRAY(Vec3dArray)
    MV_COMPACT_ARRAY(Vec4dArray)
    MV_COMPACT_ARRAY(MatrixfArray)
    MV_COMPACT_ARRAY(MatrixdArray)

#undef MV_COMPACT_ARRAY

private:
    const std::vector<unsigned>& m_firstOld;
};

void invalidateGeometry(osg::Geometry& geom)
{
    geom.dirtyDisplayList();
    geom.dirtyBound();
}

} // namespace

namespace MeshSimplify
{

std::size_t countTriangles(const osg::Geometry& geom)
{
    std::size_t triangles = 0;
    forEachTriangle(geom, [&triangles](unsigned, unsigned, unsigned) { ++triangles; });
    return triangles;
}

WeldResult weldGeometryVertices(osg::Geometry& geom, double epsilon)
{
    WeldResult result;

    auto* positions = dynamic_cast<osg::Vec3Array*>(geom.getVertexArray());
    if (!positions || positions->empty()) return result;

    // 非三角形 primitive（线段/点等）在重建索引时会被整体丢弃，直接放弃
    if (!hasOnlyTrianglePrimitives(geom))
    {
        result.supported = false;
        return result;
    }

    const std::size_t vertexCount = positions->size();
    result.before = vertexCount;

    if (epsilon <= 0.0)
    {
        const double diagonal = boundsDiagonal(vertexBounds(geom));
        epsilon = (diagonal > 0.0) ? diagonal * 1e-6 : 1e-5;
    }

    // 收集所有每顶点属性数组（含全部 UV 通道），尺寸不符则整体放弃
    std::vector<osg::Array*> attributes;
    bool supported = true;
    for (unsigned unit = 0; unit < geom.getNumTexCoordArrays(); ++unit)
    {
        osg::Array* array = geom.getTexCoordArray(unit);
        if (!array) continue;
        if (static_cast<std::size_t>(array->getNumElements()) != vertexCount ||
            !isCompactableArray(*array))
            supported = false;
        else
            attributes.push_back(array);
    }
    collectPerVertexArrays(geom, vertexCount, attributes, supported);
    if (!supported)
    {
        result.supported = false;
        return result;
    }

    const double inv = 1.0 / epsilon;
    const auto quantize = [inv](float value) -> long long {
        return static_cast<long long>(std::llround(static_cast<double>(value) * inv));
    };

    std::map<std::tuple<long long, long long, long long>, unsigned> indexMap;
    std::vector<unsigned> remap(vertexCount, 0u);
    std::vector<unsigned> firstOld;   // 新下标 -> 原下标，严格递增
    firstOld.reserve(vertexCount);

    for (unsigned i = 0; i < vertexCount; ++i)
    {
        const osg::Vec3& v = (*positions)[i];
        const auto key = std::make_tuple(quantize(v.x()), quantize(v.y()), quantize(v.z()));
        const auto it = indexMap.find(key);
        if (it != indexMap.end())
        {
            remap[i] = it->second;
            continue;
        }
        const unsigned newIndex = static_cast<unsigned>(firstOld.size());
        indexMap.emplace(key, newIndex);
        firstOld.push_back(i);
        remap[i] = newIndex;
    }

    result.after = firstOld.size();
    result.welded = firstOld.size() < vertexCount;

    // 所有 primitive set 展平为单个 GL_TRIANGLES 索引缓冲（按段展开 strip/fan）
    osg::ref_ptr<osg::DrawElementsUInt> indices = new osg::DrawElementsUInt(osg::PrimitiveSet::TRIANGLES);
    indices->reserve(countTriangles(geom) * 3);
    forEachTriangle(geom, [&indices, &remap, vertexCount](unsigned a, unsigned b, unsigned c) {
        // 越界索引会让 Simplifier 读到 _pointList 之外的数据，直接丢弃该面
        if (a >= vertexCount || b >= vertexCount || c >= vertexCount) return;
        indices->push_back(remap[a]);
        indices->push_back(remap[b]);
        indices->push_back(remap[c]);
    });

    geom.removePrimitiveSet(0, geom.getNumPrimitiveSets());
    geom.addPrimitiveSet(indices.get());

    if (result.welded)
    {
        // 顶点与全部属性数组使用同一 firstOld 压缩，保证长度严格一致
        CompactArrayVisitor compact(firstOld);
        geom.getVertexArray()->accept(compact);
        for (osg::Array* array : attributes) array->accept(compact);
    }
    invalidateGeometry(geom);
    return result;
}

void rebuildNormals(osg::Geometry& geom, double creaseAngleRadians)
{
    geom.setNormalArray(nullptr);

    osg::ref_ptr<osg::Geode> holder = new osg::Geode;
    holder->addDrawable(&geom);

    osgUtil::SmoothingVisitor smoother;
    smoother.setCreaseAngle(creaseAngleRadians);
    holder->accept(smoother);

    holder->removeDrawables(0, holder->getNumDrawables());
    invalidateGeometry(geom);
}

SimplifyOutcome simplifyGeometry(osg::Geometry& geom, const SimplifyOptions& options)
{
    SimplifyOutcome outcome;

    auto* positions = dynamic_cast<osg::Vec3Array*>(geom.getVertexArray());
    if (!positions || positions->empty())
    {
        outcome.supported = false;
        return outcome;
    }
    if (!hasOnlyTrianglePrimitives(geom))
    {
        outcome.supported = false;
        return outcome;
    }

    outcome.verticesBefore = positions->size();
    outcome.trianglesBefore = countTriangles(geom);
    if (options.ratio >= 0.999f || outcome.trianglesBefore < 4) return outcome;

    const double diagonalBefore = boundsDiagonal(vertexBounds(geom));

    const WeldResult weld = weldGeometryVertices(geom);
    if (!weld.supported)
    {
        outcome.supported = false;
        return outcome;
    }

    // 焊接后顶点已共享，边折叠才真正能减少三角形；maximumError 限制单次
    // 折叠的点误差，否则小网格会被一路塌到只剩几个点（面片错乱的主因）。
    osgUtil::Simplifier simplifier(options.ratio);
    simplifier.setSmoothing(false);   // 法线统一由 rebuildNormals 按折痕角重建
    simplifier.setDoTriStrip(false);  // 输出保持普通 GL_TRIANGLES 索引网格
    if (options.maximumErrorRatio > 0.0 && diagonalBefore > 0.0)
    {
        simplifier.setMaximumError(
            static_cast<float>(diagonalBefore * options.maximumErrorRatio));
    }
    geom.accept(simplifier);

    outcome.verticesAfter = geom.getVertexArray()->getNumElements();
    outcome.trianglesAfter = countTriangles(geom);

    // 焊接按位置合并顶点，重合点上原本不同的法线只能保留一条，
    // 即使用户关掉“重建法线”，这里也必须重建，否则阴影会成片发脏。
    if (options.rebuildNormals || weld.welded)
        rebuildNormals(geom, options.creaseAngleRadians);

    // 塌陷保护：面全没 / 顶点不足以围成体 / 整体尺寸明显缩小都判定失败，
    // 由调用方保留原 drawable，避免把模型显示成"一坨乱面"。
    bool collapsed = (outcome.trianglesAfter == 0) || (outcome.verticesAfter < 4);
    if (!collapsed && diagonalBefore > 0.0)
    {
        const double diagonalAfter = boundsDiagonal(vertexBounds(geom));
        if (diagonalAfter < diagonalBefore * options.minimumExtentRatio)
            collapsed = true;
    }
    if (collapsed)
    {
        outcome.rolledBack = true;
        return outcome;
    }

    outcome.applied = true;
    return outcome;
}

} // namespace MeshSimplify
