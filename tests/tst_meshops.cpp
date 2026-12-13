// 网格焊接 / 简化回归用例：
// 对应缺陷「简化后模型的面都是乱的」——属性数组尺寸错位与几何塌陷。
// 纯几何操作，不需要 GL 上下文，用 offscreen 平台运行。

#include "render/MeshSimplify.h"

#include <osg/Array>
#include <osg/Geometry>
#include <osg/PrimitiveSet>

#include <QtTest>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace
{

const double kPi = 3.14159265358979323846;

// 24 顶点 / 12 三角形立方体，模拟加载器输出：每个面独占 4 个顶点（面法线），
// 并带两套 UV 通道，用于验证焊接后所有属性数组都同步压缩。
osg::ref_ptr<osg::Geometry> makeCube()
{
    const osg::Vec3 corners[8] = {
        {-1.0f, -1.0f, -1.0f}, {1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, -1.0f}, {-1.0f, 1.0f, -1.0f},
        {-1.0f, -1.0f, 1.0f},  {1.0f, -1.0f, 1.0f},  {1.0f, 1.0f, 1.0f},  {-1.0f, 1.0f, 1.0f}
    };
    const int faces[6][4] = {
        {0, 3, 2, 1}, {4, 5, 6, 7}, {0, 1, 5, 4},
        {1, 2, 6, 5}, {2, 3, 7, 6}, {3, 0, 4, 7}
    };
    const osg::Vec3 faceNormals[6] = {
        {0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, 1.0f}, {0.0f, -1.0f, 0.0f},
        {1.0f, 0.0f, 0.0f},  {-1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}
    };

    osg::ref_ptr<osg::Geometry> geom = new osg::Geometry;
    osg::ref_ptr<osg::Vec3Array> vertices = new osg::Vec3Array;
    osg::ref_ptr<osg::Vec3Array> normals = new osg::Vec3Array;
    osg::ref_ptr<osg::Vec2Array> uv0 = new osg::Vec2Array;
    osg::ref_ptr<osg::Vec2Array> uv1 = new osg::Vec2Array;
    osg::ref_ptr<osg::DrawElementsUInt> indices = new osg::DrawElementsUInt(GL_TRIANGLES);

    for (int f = 0; f < 6; ++f)
    {
        const unsigned base = static_cast<unsigned>(vertices->size());
        for (int k = 0; k < 4; ++k)
        {
            vertices->push_back(corners[faces[f][k]]);
            normals->push_back(faceNormals[f]);
            uv0->push_back(osg::Vec2(static_cast<float>(k & 1), static_cast<float>((k >> 1) & 1)));
            uv1->push_back(osg::Vec2(static_cast<float>(f) * 0.1f, static_cast<float>(k) * 0.25f));
        }
        indices->push_back(base + 0);
        indices->push_back(base + 1);
        indices->push_back(base + 2);
        indices->push_back(base + 0);
        indices->push_back(base + 2);
        indices->push_back(base + 3);
    }

    geom->setVertexArray(vertices.get());
    geom->setNormalArray(normals.get(), osg::Array::BIND_PER_VERTEX);
    geom->setTexCoordArray(0, uv0.get());
    geom->setTexCoordArray(1, uv1.get());
    geom->addPrimitiveSet(indices.get());
    return geom;
}

// 共享顶点、平滑法线的 UV 球：焊接前后拓扑不变，用于确认简化仍然生效
osg::ref_ptr<osg::Geometry> makeSphere(unsigned slices, unsigned stacks)
{
    osg::ref_ptr<osg::Geometry> geom = new osg::Geometry;
    osg::ref_ptr<osg::Vec3Array> vertices = new osg::Vec3Array;
    osg::ref_ptr<osg::Vec3Array> normals = new osg::Vec3Array;
    osg::ref_ptr<osg::Vec2Array> uv = new osg::Vec2Array;
    osg::ref_ptr<osg::DrawElementsUInt> indices = new osg::DrawElementsUInt(GL_TRIANGLES);

    for (unsigned i = 0; i <= stacks; ++i)
    {
        const double v = static_cast<double>(i) / static_cast<double>(stacks);
        const double phi = v * kPi;
        for (unsigned j = 0; j <= slices; ++j)
        {
            const double u = static_cast<double>(j) / static_cast<double>(slices);
            const double theta = u * 2.0 * kPi;
            const osg::Vec3 p(static_cast<float>(std::sin(phi) * std::cos(theta)),
                              static_cast<float>(std::cos(phi)),
                              static_cast<float>(std::sin(phi) * std::sin(theta)));
            vertices->push_back(p);
            normals->push_back(p);
            uv->push_back(osg::Vec2(static_cast<float>(u), static_cast<float>(v)));
        }
    }

    const unsigned row = slices + 1;
    for (unsigned i = 0; i < stacks; ++i)
    {
        for (unsigned j = 0; j < slices; ++j)
        {
            const unsigned a = i * row + j;
            const unsigned b = a + row;
            indices->push_back(a);
            indices->push_back(b);
            indices->push_back(a + 1);
            indices->push_back(a + 1);
            indices->push_back(b);
            indices->push_back(b + 1);
        }
    }

    geom->setVertexArray(vertices.get());
    geom->setNormalArray(normals.get(), osg::Array::BIND_PER_VERTEX);
    geom->setTexCoordArray(0, uv.get());
    geom->addPrimitiveSet(indices.get());
    return geom;
}

osg::ref_ptr<osg::Geometry> deepCopy(const osg::Geometry& geom)
{
    return dynamic_cast<osg::Geometry*>(
        geom.clone(osg::CopyOp::DEEP_COPY_ARRAYS | osg::CopyOp::DEEP_COPY_PRIMITIVES));
}

unsigned vertexCount(const osg::Geometry& geom)
{
    const osg::Array* vertices = geom.getVertexArray();
    return vertices ? vertices->getNumElements() : 0;
}

// 每个每顶点属性数组都必须与顶点数组等长，否则渲染会错位读取
QString attributeSizeMismatch(const osg::Geometry& geom)
{
    const unsigned count = vertexCount(geom);
    const auto check = [count](const osg::Array* array, const QString& name) -> QString {
        if (!array) return QString();
        if (array->getBinding() != osg::Array::BIND_PER_VERTEX &&
            array->getBinding() != osg::Array::BIND_UNDEFINED)
            return QString();
        if (array->getNumElements() == count) return QString();
        return QStringLiteral("%1=%2 != V=%3").arg(name)
            .arg(array->getNumElements()).arg(count);
    };

    for (unsigned unit = 0; unit < geom.getNumTexCoordArrays(); ++unit)
    {
        const QString msg = check(geom.getTexCoordArray(unit),
                                  QStringLiteral("uv%1").arg(unit));
        if (!msg.isEmpty()) return msg;
    }
    QString msg = check(geom.getNormalArray(), QStringLiteral("normal"));
    if (!msg.isEmpty()) return msg;
    msg = check(geom.getColorArray(), QStringLiteral("color"));
    if (!msg.isEmpty()) return msg;
    return QString();
}

// 返回越界索引个数
int countOutOfRangeIndices(const osg::Geometry& geom)
{
    const unsigned count = vertexCount(geom);
    int bad = 0;
    for (unsigned p = 0; p < geom.getNumPrimitiveSets(); ++p)
    {
        const osg::PrimitiveSet* ps = geom.getPrimitiveSet(p);
        if (!ps) continue;
        for (unsigned i = 0; i < ps->getNumIndices(); ++i)
        {
            if (ps->index(i) >= count) ++bad;
        }
    }
    return bad;
}

// 返回零面积三角形个数
int countDegenerateTriangles(const osg::Geometry& geom)
{
    const auto* vertices = dynamic_cast<const osg::Vec3Array*>(geom.getVertexArray());
    if (!vertices) return 0;
    int degenerate = 0;
    for (unsigned p = 0; p < geom.getNumPrimitiveSets(); ++p)
    {
        const osg::PrimitiveSet* ps = geom.getPrimitiveSet(p);
        if (!ps || ps->getMode() != osg::PrimitiveSet::TRIANGLES) continue;
        for (unsigned i = 0; i + 2 < ps->getNumIndices(); i += 3)
        {
            const osg::Vec3& a = (*vertices)[ps->index(i)];
            const osg::Vec3& b = (*vertices)[ps->index(i + 1)];
            const osg::Vec3& c = (*vertices)[ps->index(i + 2)];
            if (((b - a) ^ (c - a)).length() < 1e-6f) ++degenerate;
        }
    }
    return degenerate;
}

osg::BoundingBox boundsOf(const osg::Geometry& geom)
{
    osg::BoundingBox bb;
    const auto* vertices = dynamic_cast<const osg::Vec3Array*>(geom.getVertexArray());
    if (!vertices) return bb;
    for (const auto& v : *vertices) bb.expandBy(v);
    return bb;
}

double diagonalOf(const osg::Geometry& geom)
{
    const osg::BoundingBox bb = boundsOf(geom);
    if (!bb.valid()) return 0.0;
    const double dx = static_cast<double>(bb.xMax()) - static_cast<double>(bb.xMin());
    const double dy = static_cast<double>(bb.yMax()) - static_cast<double>(bb.yMin());
    const double dz = static_cast<double>(bb.zMax()) - static_cast<double>(bb.zMin());
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

// 两个相距很远的 quad strip，写成单一个 DrawArrayLengths（各段独立绘制）。
// 每段 2 个三角形（面积共 2）；若把它当成一条连续 strip，会凭空生成
// 跨越两段的大三角形，面积成百上千。
osg::ref_ptr<osg::Geometry> makeArrayLengthsStrips()
{
    osg::ref_ptr<osg::Geometry> geom = new osg::Geometry;
    osg::ref_ptr<osg::Vec3Array> vertices = new osg::Vec3Array;
    vertices->push_back(osg::Vec3(0.0f, 0.0f, 0.0f));
    vertices->push_back(osg::Vec3(1.0f, 0.0f, 0.0f));
    vertices->push_back(osg::Vec3(0.0f, 1.0f, 0.0f));
    vertices->push_back(osg::Vec3(1.0f, 1.0f, 0.0f));
    vertices->push_back(osg::Vec3(0.0f, 0.0f, 100.0f));
    vertices->push_back(osg::Vec3(1.0f, 0.0f, 100.0f));
    vertices->push_back(osg::Vec3(0.0f, 1.0f, 100.0f));
    vertices->push_back(osg::Vec3(1.0f, 1.0f, 100.0f));

    osg::ref_ptr<osg::DrawArrayLengths> strips =
        new osg::DrawArrayLengths(GL_TRIANGLE_STRIP, 0);
    strips->push_back(4);
    strips->push_back(4);

    geom->setVertexArray(vertices.get());
    geom->addPrimitiveSet(strips.get());
    return geom;
}

double triangleAreaSum(const osg::Geometry& geom)
{
    const auto* vertices = dynamic_cast<const osg::Vec3Array*>(geom.getVertexArray());
    if (!vertices) return 0.0;
    const unsigned n = vertices->size();
    double sum = 0.0;
    const auto area = [&](unsigned a, unsigned b, unsigned c) {
        if (a >= n || b >= n || c >= n) return;
        sum += (((*vertices)[b] - (*vertices)[a]) ^ ((*vertices)[c] - (*vertices)[a])).length() * 0.5;
    };
    for (unsigned p = 0; p < geom.getNumPrimitiveSets(); ++p)
    {
        const osg::PrimitiveSet* ps = geom.getPrimitiveSet(p);
        if (!ps) continue;
        const auto walk = [&](unsigned base, unsigned count) {
            if (ps->getMode() == GL_TRIANGLES)
            {
                for (unsigned i = 0; i + 2 < count; i += 3)
                    area(ps->index(base + i), ps->index(base + i + 1), ps->index(base + i + 2));
            }
            else if (ps->getMode() == GL_TRIANGLE_STRIP)
            {
                for (unsigned i = 0; i + 2 < count; ++i)
                {
                    unsigned a = ps->index(base + i), b = ps->index(base + i + 1), c = ps->index(base + i + 2);
                    if (i & 1u) std::swap(a, b);
                    area(a, b, c);
                }
            }
        };
        if (const auto* lengths = dynamic_cast<const osg::DrawArrayLengths*>(ps))
        {
            unsigned base = 0;
            for (GLsizei len : *lengths)
            {
                if (len > 0) { walk(base, static_cast<unsigned>(len)); base += static_cast<unsigned>(len); }
            }
        }
        else
        {
            walk(0, ps->getNumIndices());
        }
    }
    return sum;
}

// 每个顶点法线与它任一个邻接面法线的夹角，取这些“最小偏差”中的最大值。
// 折痕角 C 重建后该值应 <= C/2；若把 90° 硬边合成一条平均法线，
// 得到的是 45° 偏差的大于 C/2 的值——这就是“阴影成片发脏”。
double worstNormalToFaceAngle(const osg::Geometry& geom)
{
    const auto* vertices = dynamic_cast<const osg::Vec3Array*>(geom.getVertexArray());
    const auto* normals = dynamic_cast<const osg::Vec3Array*>(geom.getNormalArray());
    if (!vertices || !normals || vertices->empty() || normals->empty()) return -1.0;

    const unsigned n = vertices->size();
    std::vector<std::vector<osg::Vec3>> faces(n);
    for (unsigned p = 0; p < geom.getNumPrimitiveSets(); ++p)
    {
        const osg::PrimitiveSet* ps = geom.getPrimitiveSet(p);
        if (!ps || ps->getMode() != osg::PrimitiveSet::TRIANGLES) continue;
        for (unsigned i = 0; i + 2 < ps->getNumIndices(); i += 3)
        {
            const unsigned ia = ps->index(i), ib = ps->index(i + 1), ic = ps->index(i + 2);
            if (ia >= n || ib >= n || ic >= n) continue;
            osg::Vec3 fn = ((*vertices)[ib] - (*vertices)[ia]) ^ ((*vertices)[ic] - (*vertices)[ia]);
            if (fn.length2() < 1e-20f) continue;
            fn.normalize();
            faces[ia].push_back(fn);
            faces[ib].push_back(fn);
            faces[ic].push_back(fn);
        }
    }

    double worst = 0.0;
    for (unsigned i = 0; i < n && i < normals->size(); ++i)
    {
        const osg::Vec3& vn = (*normals)[i];
        if (vn.length2() < 1e-12f || faces[i].empty()) continue;
        double best = 180.0;
        for (const osg::Vec3& fn : faces[i])
        {
            double c = double(vn * fn) / (double(vn.length()) * double(fn.length()));
            c = std::max(-1.0, std::min(1.0, c));
            best = std::min(best, std::acos(c) * 180.0 / kPi);
        }
        worst = std::max(worst, best);
    }
    return worst;
}

} // namespace

class MeshOpsTest : public QObject
{
    Q_OBJECT

private slots:
    void weldCompactsEveryPerVertexArray();
    void weldLeavesNonTriangleGeometryUntouched();
    void cubeSimplifyKeepsShape();
    void sphereSimplifyReachesTarget();
    void rebuildNormalsRespectsCreaseAngle();
    void weldThenRebuildKeepsHardEdgeNormals();
    // DrawArrayLengths 的每段是独立 strip，不能跨段连成一条
    void drawArrayLengthsStripsStaySeparate();
};

// 复现旧缺陷：只改 unit-0 UV，uv1/法线仍是旧长度 -> 属性错位
void MeshOpsTest::weldCompactsEveryPerVertexArray()
{
    osg::ref_ptr<osg::Geometry> geom = makeCube();
    QCOMPARE(vertexCount(*geom), 24u);

    const MeshSimplify::WeldResult result = MeshSimplify::weldGeometryVertices(*geom);
    QVERIFY(result.supported);
    QVERIFY(result.welded);
    QCOMPARE(result.before, std::size_t(24));
    QCOMPARE(result.after, std::size_t(8));
    QCOMPARE(vertexCount(*geom), 8u);

    QVERIFY2(attributeSizeMismatch(*geom).isEmpty(),
             qPrintable(attributeSizeMismatch(*geom)));

    // UV1 必须跟着顶点一起压缩，不能停留在 24
    const osg::Array* uv1 = geom->getTexCoordArray(1);
    QVERIFY(uv1);
    QCOMPARE(uv1->getNumElements(), 8u);

    // 索引全部指向有效顶点，且仍是 12 个三角形
    QCOMPARE(countOutOfRangeIndices(*geom), 0);
    QCOMPARE(MeshSimplify::countTriangles(*geom), std::size_t(12));
}

void MeshOpsTest::weldLeavesNonTriangleGeometryUntouched()
{
    osg::ref_ptr<osg::Geometry> geom = new osg::Geometry;
    osg::ref_ptr<osg::Vec3Array> vertices = new osg::Vec3Array;
    vertices->push_back(osg::Vec3(0.0f, 0.0f, 0.0f));
    vertices->push_back(osg::Vec3(1.0f, 0.0f, 0.0f));
    vertices->push_back(osg::Vec3(0.0f, 1.0f, 0.0f));
    vertices->push_back(osg::Vec3(0.0f, 0.0f, 0.0f));   // 与 0 重合
    osg::ref_ptr<osg::DrawElementsUInt> lines = new osg::DrawElementsUInt(GL_LINES);
    for (unsigned i = 0; i + 1 < 4; i += 2)
    {
        lines->push_back(i);
        lines->push_back(i + 1);
    }
    geom->setVertexArray(vertices.get());
    geom->addPrimitiveSet(lines.get());

    const MeshSimplify::WeldResult weld = MeshSimplify::weldGeometryVertices(*geom);
    QVERIFY(!weld.supported);
    QCOMPARE(vertexCount(*geom), 4u);
    QCOMPARE(geom->getNumPrimitiveSets(), 1u);
    QCOMPARE(geom->getPrimitiveSet(0)->getMode(), static_cast<GLenum>(GL_LINES));

    MeshSimplify::SimplifyOptions options;
    options.ratio = 0.5f;
    const MeshSimplify::SimplifyOutcome outcome = MeshSimplify::simplifyGeometry(*geom, options);
    QVERIFY(!outcome.supported);
    QVERIFY(!outcome.applied);
    QCOMPARE(vertexCount(*geom), 4u);
}

// 复现旧缺陷：50% 简化把 8 顶点立方体塌成 5 个点 / 6 个面
void MeshOpsTest::cubeSimplifyKeepsShape()
{
    osg::ref_ptr<osg::Geometry> geom = makeCube();
    const double diagonalBefore = diagonalOf(*geom);
    QVERIFY(diagonalBefore > 0.0);

    MeshSimplify::SimplifyOptions options;
    options.ratio = 0.5f;
    options.rebuildNormals = true;
    const MeshSimplify::SimplifyOutcome outcome = MeshSimplify::simplifyGeometry(*geom, options);

    QVERIFY(outcome.applied);
    QVERIFY(!outcome.rolledBack);
    QCOMPARE(outcome.trianglesBefore, std::size_t(12));
    // 旧实现此处只剩 5 个顶点 / 6 个三角形（立方体被塌掉三个角）
    QVERIFY2(outcome.trianglesAfter >= 10,
             qPrintable(QStringLiteral("triangles %1").arg(outcome.trianglesAfter)));
    QVERIFY2(outcome.verticesAfter >= 7,
             qPrintable(QStringLiteral("vertices %1").arg(outcome.verticesAfter)));

    // 形状没有塌陷
    QVERIFY2(diagonalOf(*geom) >= diagonalBefore * 0.75,
             qPrintable(QStringLiteral("diagonal %1 -> %2").arg(diagonalBefore).arg(diagonalOf(*geom))));

    QCOMPARE(countOutOfRangeIndices(*geom), 0);
    QCOMPARE(countDegenerateTriangles(*geom), 0);
    {
        const QString mismatch = attributeSizeMismatch(*geom);
        QVERIFY2(mismatch.isEmpty(), qPrintable(mismatch));
    }
    QCOMPARE(static_cast<unsigned>(geom->getNormalArray()->getNumElements()), vertexCount(*geom));
}

void MeshOpsTest::sphereSimplifyReachesTarget()
{
    osg::ref_ptr<osg::Geometry> geom = makeSphere(32, 16);
    const std::size_t trianglesBefore = MeshSimplify::countTriangles(*geom);
    QVERIFY(trianglesBefore > 500);

    MeshSimplify::SimplifyOptions options;
    options.ratio = 0.5f;
    const MeshSimplify::SimplifyOutcome outcome = MeshSimplify::simplifyGeometry(*geom, options);

    QVERIFY(outcome.applied);
    const double achieved = static_cast<double>(outcome.trianglesAfter) /
                            static_cast<double>(trianglesBefore);
    QVERIFY2(achieved > 0.3 && achieved < 0.7,
             qPrintable(QStringLiteral("triangle ratio %1").arg(achieved)));

    QCOMPARE(countOutOfRangeIndices(*geom), 0);
    {
        const QString mismatch = attributeSizeMismatch(*geom);
        QVERIFY2(mismatch.isEmpty(), qPrintable(mismatch));
    }
    QVERIFY(diagonalOf(*geom) > 0.9);   // 球半径 1，简化后尺寸不变
}

void MeshOpsTest::rebuildNormalsRespectsCreaseAngle()
{
    // 焊接后的立方体在 180° 折痕角下顶点保持 8 个
    osg::ref_ptr<osg::Geometry> smooth = makeCube();
    QVERIFY(MeshSimplify::weldGeometryVertices(*smooth).welded);
    MeshSimplify::rebuildNormals(*smooth, kPi);
    QCOMPARE(vertexCount(*smooth), 8u);
    QCOMPARE(static_cast<unsigned>(smooth->getNormalArray()->getNumElements()), 8u);

    // 30° 折痕角必须把硬边拆开（顶点数增加），而不是整体抹平
    osg::ref_ptr<osg::Geometry> creased = makeCube();
    QVERIFY(MeshSimplify::weldGeometryVertices(*creased).welded);
    MeshSimplify::rebuildNormals(*creased, 30.0 * kPi / 180.0);
    QVERIFY2(vertexCount(*creased) > 8u,
             qPrintable(QStringLiteral("V=%1").arg(vertexCount(*creased))));
}

// 用户反馈：2CylinderEngine.glb 简化后阴影不光滑。根因是按位置焊接把
// 硬边处重合的顶点合成一个，再按 180° 全平滑平均，得到一条 45° 的错位法线。
// 这里固定住两条不变式：焊接后重建必须按折痕角把硬边重新拆开；
// 简化后无论是否勾选“重建法线”，都不能留下合并点上错位的旧法线。
void MeshOpsTest::weldThenRebuildKeepsHardEdgeNormals()
{
    const double crease = 60.0;

    // 立方体每个面独占 4 个顶点（全硬边），焊接 24 -> 8 后必须拆回逐面法线
    osg::ref_ptr<osg::Geometry> rebuilt = makeCube();
    QVERIFY(MeshSimplify::weldGeometryVertices(*rebuilt).welded);
    QCOMPARE(vertexCount(*rebuilt), 8u);
    MeshSimplify::rebuildNormals(*rebuilt, crease * kPi / 180.0);
    QVERIFY2(worstNormalToFaceAngle(*rebuilt) <= crease / 2.0 + 0.5,
             qPrintable(QStringLiteral("rebuilt worst=%1deg V=%2")
                            .arg(worstNormalToFaceAngle(*rebuilt), 0, 'f', 2)
                            .arg(vertexCount(*rebuilt))));

    // 简化：默认选项按折痕角重建
    osg::ref_ptr<osg::Geometry> simplified = makeCube();
    MeshSimplify::SimplifyOptions options;
    options.ratio = 0.5f;
    QVERIFY(MeshSimplify::simplifyGeometry(*simplified, options).supported);
    QVERIFY2(worstNormalToFaceAngle(*simplified) <= crease / 2.0 + 5.0,
             qPrintable(QStringLiteral("simplified worst=%1deg V=%2")
                            .arg(worstNormalToFaceAngle(*simplified), 0, 'f', 2)
                            .arg(vertexCount(*simplified))));

    // 即使关掉“重建法线”，焊接过的网格也必须重建
    osg::ref_ptr<osg::Geometry> kept = makeCube();
    options.rebuildNormals = false;
    QVERIFY(MeshSimplify::simplifyGeometry(*kept, options).supported);
    QVERIFY2(worstNormalToFaceAngle(*kept) <= crease / 2.0 + 5.0,
             qPrintable(QStringLiteral("kept worst=%1deg")
                            .arg(worstNormalToFaceAngle(*kept), 0, 'f', 2)));
}

// 复现真实模型缺陷：cube_mapped_torus.osgt 的三角形存放在一个
// DrawArrayLengths（77 段独立 strip）里。旧实现把整段当成一条 strip，
// 跨段生成大量原模型不存在的面，简化后看起来“面都是乱的”。
void MeshOpsTest::drawArrayLengthsStripsStaySeparate()
{
    osg::ref_ptr<osg::Geometry> geom = makeArrayLengthsStrips();

    QCOMPARE(MeshSimplify::countTriangles(*geom), std::size_t(4));
    QVERIFY2(std::abs(triangleAreaSum(*geom) - 2.0) < 1e-4,
             qPrintable(QStringLiteral("area %1").arg(triangleAreaSum(*geom))));

    // 焊接后仍是 4 个三角形，面积不应因跨段伪面而暴涨
    QVERIFY(MeshSimplify::weldGeometryVertices(*geom).supported);
    QCOMPARE(MeshSimplify::countTriangles(*geom), std::size_t(4));
    QVERIFY2(std::abs(triangleAreaSum(*geom) - 2.0) < 1e-4,
             qPrintable(QStringLiteral("weld area %1").arg(triangleAreaSum(*geom))));
    QCOMPARE(countOutOfRangeIndices(*geom), 0);

    MeshSimplify::SimplifyOptions options;
    options.ratio = 0.5f;
    const MeshSimplify::SimplifyOutcome outcome = MeshSimplify::simplifyGeometry(*geom, options);
    QVERIFY(outcome.supported);
    if (outcome.applied)
    {
        QVERIFY2(outcome.trianglesAfter <= 4u,
                 qPrintable(QStringLiteral("trianglesAfter %1").arg(outcome.trianglesAfter)));
        // 两段相距 100，跨段折叠会造成巨大三角形；面积必须仍在同一量级
        QVERIFY2(triangleAreaSum(*geom) <= 4.0,
                 qPrintable(QStringLiteral("simplified area %1").arg(triangleAreaSum(*geom))));
        QCOMPARE(countOutOfRangeIndices(*geom), 0);
    }
}

QTEST_GUILESS_MAIN(MeshOpsTest)

#include "tst_meshops.moc"
