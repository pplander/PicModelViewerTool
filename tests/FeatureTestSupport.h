// 功能测试公共支撑：测试几何体、事件注入、抓帧等工具，以及进程级
// 初始化/收尾（GL 默认格式、OSG 通知、GDAL 反注册、强制退出）。
//
// 每个测试可执行文件只编译一个目标文件（外加 moc），因此这里的自由
// 函数放在匿名命名空间里不会产生重复符号。
#pragma once

#include <QtTest>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QFrame>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QSpinBox>
#include <QStackedWidget>
#include <QSurfaceFormat>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTimer>
#include <QTreeView>
#include <QTreeWidget>
#include <QUrl>

#include "commands/EditCommand.h"

#include <osg/BlendFunc>
#include <osg/CullFace>
#include <osg/Depth>
#include <osg/LineWidth>
#include <osg/Material>
#include <osg/Point>
#include <osg/PolygonMode>
#include <osg/PolygonOffset>
#include <osg/ShadeModel>
#include "core/FormatRegistry.h"
#include "core/GdalInit.h"
#include "core/I18nManager.h"
#include "core/Logger.h"
#include "core/SettingsService.h"
#include "loader/AsyncModelLoader.h"
#include "loader/ModelLoader.h"
#include "render/OSGWidget.h"
#include "render/PostProcessManager.h"
#include "render/PreProcessManager.h"
#include "ui/ImageViewerWidget.h"
#include "ui/MainWindow.h"
#include "ui/MaterialPreviewWidget.h"
#include "ui/NodeEditorDock.h"
#include "ui/SceneTreeDock.h"
#include "ui/VectorViewerWidget.h"
#include "ui/WelcomeWidget.h"

#include <osg/ComputeBoundsVisitor>
#include <osg/CopyOp>
#include <osg/Geode>
#include <osg/Geometry>
#include <osg/Group>
#include <osg/Material>
#include <osg/MatrixTransform>
#include <osg/Notify>
#include <osg/Texture2D>
#include <osg/TexMat>
#include <osgDB/ReadFile>
#include <osgDB/WriteFile>
#include <osgUtil/IntersectionVisitor>
#include <osgUtil/LineSegmentIntersector>

#include <gdal_priv.h>

#include <array>
#include <cstdio>
#include <cstdlib>
#include <functional>

#include <windows.h>

namespace {

// ---------------------------------------------------------------------------
// 测试几何体
// ---------------------------------------------------------------------------

std::array<osg::Vec3, 4> faceCorners(int face)
{
    const float h = 1.0f;
    switch (face)
    {
    case 0: return { osg::Vec3( h, -h, -h), osg::Vec3( h,  h, -h), osg::Vec3( h,  h,  h), osg::Vec3( h, -h,  h) };
    case 1: return { osg::Vec3(-h, -h,  h), osg::Vec3(-h,  h,  h), osg::Vec3(-h,  h, -h), osg::Vec3(-h, -h, -h) };
    case 2: return { osg::Vec3(-h,  h, -h), osg::Vec3(-h,  h,  h), osg::Vec3( h,  h,  h), osg::Vec3( h,  h, -h) };
    case 3: return { osg::Vec3(-h, -h,  h), osg::Vec3(-h, -h, -h), osg::Vec3( h, -h, -h), osg::Vec3( h, -h,  h) };
    case 4: return { osg::Vec3(-h, -h,  h), osg::Vec3( h, -h,  h), osg::Vec3( h,  h,  h), osg::Vec3(-h,  h,  h) };
    default:return { osg::Vec3(-h,  h, -h), osg::Vec3( h,  h, -h), osg::Vec3( h, -h, -h), osg::Vec3(-h, -h, -h) };
    }
}

osg::Vec3 faceNormal(int face)
{
    switch (face)
    {
    case 0: return osg::Vec3( 1, 0, 0);
    case 1: return osg::Vec3(-1, 0, 0);
    case 2: return osg::Vec3( 0, 1, 0);
    case 3: return osg::Vec3( 0,-1, 0);
    case 4: return osg::Vec3( 0, 0, 1);
    default:return osg::Vec3( 0, 0,-1);
    }
}

// duplicateVertices=true 时每个三角形独占 3 个顶点（共 36 个），
// 用于验证“合并重合顶点”能真正减少顶点数。
osg::ref_ptr<osg::Geode> makeCubeGeode(bool duplicateVertices, bool withNormals = true, bool withUVs = false)
{
    osg::ref_ptr<osg::Geode> geode = new osg::Geode;
    osg::ref_ptr<osg::Geometry> geom = new osg::Geometry;

    osg::ref_ptr<osg::Vec3Array> verts = new osg::Vec3Array;
    osg::ref_ptr<osg::Vec3Array> normals = withNormals ? new osg::Vec3Array : nullptr;
    osg::ref_ptr<osg::Vec2Array> uvs = withUVs ? new osg::Vec2Array : nullptr;

    for (int f = 0; f < 6; ++f)
    {
        const auto corners = faceCorners(f);
        const osg::Vec3 n = faceNormal(f);
        if (duplicateVertices)
        {
            const osg::Vec3 tri[2][3] = {
                { corners[0], corners[1], corners[2] },
                { corners[0], corners[2], corners[3] }
            };
            for (auto& t : tri)
                for (const auto& p : t)
                {
                    verts->push_back(p);
                    if (normals) normals->push_back(n);
                    if (uvs) uvs->push_back(osg::Vec2((p.x() + 1.0f) * 0.5f, (p.y() + 1.0f) * 0.5f));
                }
            geom->addPrimitiveSet(new osg::DrawArrays(GL_TRIANGLES, f * 6, 6));
        }
        else
        {
            const unsigned base = static_cast<unsigned>(verts->size());
            for (const auto& p : corners)
            {
                verts->push_back(p);
                if (normals) normals->push_back(n);
                if (uvs) uvs->push_back(osg::Vec2((p.x() + 1.0f) * 0.5f, (p.y() + 1.0f) * 0.5f));
            }
            osg::ref_ptr<osg::DrawElementsUInt> idx = new osg::DrawElementsUInt(GL_TRIANGLES);
            idx->push_back(base);     idx->push_back(base + 1); idx->push_back(base + 2);
            idx->push_back(base);     idx->push_back(base + 2); idx->push_back(base + 3);
            geom->addPrimitiveSet(idx.get());
        }
    }

    geom->setVertexArray(verts.get());
    if (normals) geom->setNormalArray(normals.get(), osg::Array::BIND_PER_VERTEX);
    if (uvs) geom->setTexCoordArray(0, uvs.get());
    geode->addDrawable(geom.get());
    return geode;
}

// 世界坐标包围盒（与 NodeEditorDock 对齐操作使用的口径一致）
osg::BoundingBox worldBounds(osg::Node* node)
{
    osg::BoundingBox bb;
    if (!node) return bb;
    osg::ComputeBoundsVisitor cbv;
    cbv.setTraversalMask(0xFFFFFFFFu);
    node->accept(cbv);
    const osg::BoundingBox& local = cbv.getBoundingBox();
    if (!local.valid()) return bb;
    // ComputeBoundsVisitor 已包含被访问节点自身的局部矩阵，所以 local 在
    // 父节点坐标系，需要乘父节点的世界矩阵（与 NodeEditorDock 一致）。
    osg::Matrix world;
    if (node->getNumParents() > 0)
    {
        const osg::MatrixList parentWorld = node->getParent(0)->getWorldMatrices();
        if (!parentWorld.empty()) world = parentWorld.front();
    }
    else
    {
        const osg::MatrixList ml = node->getWorldMatrices();
        if (!ml.empty()) world = ml.front();
    }
    for (int i = 0; i < 8; ++i)
    {
        const osg::Vec3 c((i & 1) ? local.xMax() : local.xMin(),
                          (i & 2) ? local.yMax() : local.yMin(),
                          (i & 4) ? local.zMax() : local.zMin());
        bb.expandBy(c * world);
    }
    return bb;
}

struct CountVisitor : public osg::NodeVisitor
{
    unsigned vertices = 0;
    unsigned triangles = 0;

    CountVisitor() : NodeVisitor(TRAVERSE_ALL_CHILDREN)
    {
        setNodeMaskOverride(0xFFFFFFFFu);
    }

    void apply(osg::Geode& g) override
    {
        for (unsigned i = 0; i < g.getNumDrawables(); ++i)
        {
            auto* geom = dynamic_cast<osg::Geometry*>(g.getDrawable(i));
            if (!geom) continue;
            if (auto* va = dynamic_cast<osg::Vec3Array*>(geom->getVertexArray()))
                vertices += static_cast<unsigned>(va->size());
            for (unsigned p = 0; p < geom->getNumPrimitiveSets(); ++p)
            {
                osg::PrimitiveSet* ps = geom->getPrimitiveSet(p);
                if (!ps) continue;
                unsigned n = ps->getNumIndices();
                if (n == 0)
                {
                    if (auto* da = dynamic_cast<osg::DrawArrays*>(ps))
                        n = static_cast<unsigned>(da->getCount());
                }
                if (ps->getMode() == GL_TRIANGLES)
                    triangles += n / 3;
            }
        }
        traverse(g);
    }
};

unsigned countVertices(osg::Node* node)
{
    CountVisitor cv;
    if (node) node->accept(cv);
    return cv.vertices;
}

unsigned countTriangles(osg::Node* node)
{
    CountVisitor cv;
    if (node) node->accept(cv);
    return cv.triangles;
}

// 计算与给定背景色明显不同的像素数量
int nonBackgroundPixels(const QImage& img, QRgb bg, int tolerance = 24)
{
    if (img.isNull()) return 0;
    int count = 0;
    const int stepX = std::max(1, img.width() / 160);
    const int stepY = std::max(1, img.height() / 160);
    for (int y = 0; y < img.height(); y += stepY)
        for (int x = 0; x < img.width(); x += stepX)
        {
            const QRgb c = img.pixel(x, y);
            if (std::abs(qRed(c) - qRed(bg)) > tolerance ||
                std::abs(qGreen(c) - qGreen(bg)) > tolerance ||
                std::abs(qBlue(c) - qBlue(bg)) > tolerance)
                ++count;
        }
    return count;
}

// 直接向控件投递鼠标事件，避免 QTest::mouseMove 依赖真实光标位置而
// 在非前台窗口中丢失事件。
void sendMouseMove(QWidget* w, const QPoint& pos)
{
    QMouseEvent ev(QEvent::MouseMove, QPointF(pos), QPointF(w->mapToGlobal(pos)),
                   Qt::NoButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(w, &ev);
}

// 反复投递悬停事件直到条件成立：reportCursorPosition 内部有 40ms 节流，
// 单次投递可能恰好落在节流窗口内被丢弃，而 QTRY_VERIFY 不会重复触发动作。
bool hoverUntil(QWidget* w, const QPoint& pos, const std::function<bool()>& cond,
                int timeoutMs = 3000)
{
    QElapsedTimer timer;
    timer.start();
    while (!cond() && timer.elapsed() < timeoutMs)
    {
        sendMouseMove(w, pos);
        QTest::qWait(50);
    }
    return cond();
}

void sendMouseClick(QWidget* w, const QPoint& pos)
{
    QMouseEvent press(QEvent::MouseButtonPress, QPointF(pos), QPointF(w->mapToGlobal(pos)),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(w, &press);
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(pos), QPointF(w->mapToGlobal(pos)),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(w, &release);
}

// 直接投递一次完整按键（按下 + 释放）。显式给出 text 才能精确模拟大小写与
// 符号键：QTest::keyClick 对 '>'、'S' 等不保证 text 字段，而 OSG 的 handler
// 正是靠 text（大小写）区分功能的。
void sendKey(QWidget* w, int key, const QString& text, Qt::KeyboardModifiers mods = Qt::NoModifier)
{
    QKeyEvent press(QEvent::KeyPress, key, mods, text);
    QApplication::sendEvent(w, &press);
    QKeyEvent release(QEvent::KeyRelease, key, mods, text);
    QApplication::sendEvent(w, &release);
}

// 自动关闭模态对话框：网格操作成功后会弹提示框，测试里必须自动确认，
// 否则 QTest 会永久阻塞在嵌套事件循环里。
class ModalCloser : public QObject
{
public:
    ModalCloser()
    {
        connect(&m_timer, &QTimer::timeout, this, [this]() {
            if (QWidget* modal = QApplication::activeModalWidget())
            {
                modal->close();
                ++m_closed;
            }
        });
        m_timer.start(40);
    }

    int closed() const { return m_closed; }

private:
    QTimer m_timer;
    int m_closed = 0;
};

// 场景包装层下的后处理相机查找（按节点名）
osg::Camera* findCameraByName(osg::Group* root, const std::string& name)
{
    if (!root)
        return nullptr;
    for (unsigned i = 0; i < root->getNumChildren(); ++i)
    {
        auto* cam = dynamic_cast<osg::Camera*>(root->getChild(i));
        if (cam && cam->getName() == name)
            return cam;
    }
    return nullptr;
}

// 全屏 quad 上 uEffectMask uniform 的当前值（-1 表示未装配）
int quadEffectMask(osg::Camera* postCamera)
{
    if (!postCamera || postCamera->getNumChildren() == 0)
        return -1;
    osg::StateSet* ss = postCamera->getChild(0)->getStateSet();
    if (!ss)
        return -1;
    const osg::StateSet::UniformList& ul = ss->getUniformList();
    const auto it = ul.find("uEffectMask");
    if (it == ul.end())
        return -1;
    int mask = -1;
    it->second.first->get(mask);
    return mask;
}

// 创建一个已显示并可抓帧的 OSG 控件
struct RenderHarness
{
    OSGWidget widget;

    RenderHarness()
    {
        // 固定尺寸：避免窗口在无交互会话中被系统/窗口管理器压扁，导致
        // grabFramebuffer 尺寸漂移、像素断言失去意义。
        widget.setFixedSize(480, 360);
        widget.move(40, 40);
        widget.show();
    }

    bool ready() const
    {
        return QTest::qWaitForWindowExposed(const_cast<OSGWidget*>(&widget), 5000);
    }
};

// 用 GDAL 现场造一张 64x48 单波段 GeoTIFF（栅格异步加载用例的输入）
QString createGeoTiff(const QString& outDir, const QString& name)
{
    GDALDriver* driver = GetGDALDriverManager()->GetDriverByName("GTiff");
    if (!driver)
        return QString();

    const QByteArray path = QDir(outDir).filePath(name).toUtf8();
    GDALDataset* ds = driver->Create(path.constData(), 64, 48, 1, GDT_Byte, nullptr);
    if (!ds)
        return QString();

    double geoTransform[6] = { 100.0, 0.5, 0.0, 40.0, 0.0, -0.5 };
    ds->SetGeoTransform(geoTransform);

    unsigned char row[64];
    for (int y = 0; y < 48; ++y)
    {
        for (int x = 0; x < 64; ++x)
            row[x] = static_cast<unsigned char>((x + y) % 256);
        if (ds->GetRasterBand(1)->RasterIO(GF_Write, 0, y, 64, 1, row, 64, 1,
                                           GDT_Byte, 0, 0) != CE_None)
        {
            GDALClose(ds);
            return QString();
        }
    }

    GDALClose(ds);
    return QString::fromUtf8(path);
}

// 某个控件（含子控件）里是否有标签文本包含 needle
bool anyLabelContains(const QWidget& root, const QString& needle)
{
    const QList<QLabel*> labels = root.findChildren<QLabel*>();
    for (QLabel* label : labels)
    {
        if (label->text().contains(needle))
            return true;
    }
    return false;
}

// 把 OSG notify 输出到 stderr，便于测试中定位着色器/FBO 失败。
struct StderrNotifyHandler : public osg::NotifyHandler
{
    void notify(osg::NotifySeverity level, const char* msg) override
    {
        std::fprintf(stderr, "OSG[%d] %s", static_cast<int>(level), msg);
    }
};

// 各用例统一的 main 流程：先设 GL 默认格式与 OSG 通知级别，再创建
// QApplication 交给 QTest 执行。OSG / GDAL 的进程级单例在 DLL 卸载阶段存在
// 第三方缺陷，测试结束后直接终止进程（与 tst_pipeline 一致），避免 ctest
// 误报崩溃。
template <typename TestClass>
int runFeatureTests(int argc, char** argv)
{
    QSurfaceFormat format;
    format.setVersion(2, 1);
    format.setProfile(QSurfaceFormat::CompatibilityProfile);
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setSamples(4);
    format.setDepthBufferSize(24);
    format.setStencilBufferSize(8);
    QSurfaceFormat::setDefaultFormat(format);

    osg::setNotifyHandler(new StderrNotifyHandler);
    osg::setNotifyLevel(osg::WARN);

    QApplication app(argc, argv);

    TestClass tc;
    const int rc = QTest::qExec(&tc, argc, argv);

    osgDB::Registry::instance(true);
    shutdownGdal();

    std::fflush(stdout);
    std::fflush(stderr);

    ::TerminateProcess(::GetCurrentProcess(), static_cast<UINT>(rc));
    return rc;
}

} // namespace
