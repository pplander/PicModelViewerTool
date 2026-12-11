// 功能级自动化测试：直接驱动渲染控件、编辑面板与命令对象，覆盖
// 显示模式、拾取、光标世界坐标、前/后处理、材质预览、网格修复、
// UV 缩放/偏移、编辑历史、图片/矢量查看器与场景导出。
//
// 与 tst_pipeline 不同，本用例需要真实的 OpenGL 上下文（QOpenGLWidget），
// 因此不设置 QT_QPA_PLATFORM=offscreen，而是在当前桌面会话中创建窗口。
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

} // namespace

class FeatureTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void loaderRoundTrip();
    void asyncLoader();

    void widgetDisplayModes();
    void widgetLightingAndHandlers();
    void widgetSelection();
    void widgetPickingAndCursor();
    void widgetCursorPrePostConsistency();
    void postProcessAllEffects();
    void preProcessAllEffects();

    void materialPreviewWidget();
    void imageViewerWidget();
    void vectorViewerWidget();

    void nodeEditorMeshOps();
    void nodeEditorTextureUv();
    void nodeEditorTabGating();
    void nodeEditorTransformPreviewCommit();
    void nodeEditorMaterialScopeCow();
    void nodeEditorMaterialNoSideEffects();
    void nodeEditorSceneTreeStateRestore();
    void nodeEditorCreaseAngle();
    void editCommands();
    void nodeEditorMaterialRenderOptions();
    void nodeEditorTextureRemoveWrap();
    void nodeEditorTextureOverridesSubtree();
    void sceneTreeHeaderFillsWidth();
    void nodeEditorTransformAndSceneControls();
    void viewerPickAndHover();
    void materialToggleInMainWindow();
    void materialToggleAfterTreeSelection();
    void exportSceneRoundTrip();
    void themesAndTranslations();
    void mainWindowDockLayoutRestore();
    void languageSwitchRetranslatesUi();
    void menuItemsHaveIcons();
    void welcomePageDropOpensFile();
    void viewerKeyboardShortcuts();
    void mainWindowKeyboardMenuSync();
    void openMultipleModels();
    void importModelsAppends();
    void openMultipleVectorsMerges();
    void openImagesKeepsFirst();
    void onDemandRenderingStopsWhenIdle();
    void rasterLoadIsAsync();

private:
    QTemporaryDir m_tmp;
    QString m_cubeFile;
    std::unique_ptr<ModalCloser> m_modalCloser;
};

void FeatureTest::initTestCase()
{
    Logger::init(QDir::tempPath() + QStringLiteral("/modelviewer_feature_test_logs"));
    ensureGdalRegistered();

    QVERIFY(m_tmp.isValid());

    osg::ref_ptr<osg::Group> root = new osg::Group;
    root->addChild(makeCubeGeode(true));
    m_cubeFile = QDir(m_tmp.path()).filePath(QStringLiteral("feature_cube.osgb"));
    QVERIFY(osgDB::writeNodeFile(*root, m_cubeFile.toStdString()));
    QVERIFY(QFileInfo(m_cubeFile).size() > 0);

    m_modalCloser = std::make_unique<ModalCloser>();
}

void FeatureTest::cleanupTestCase()
{
    m_modalCloser.reset();
    Logger::shutdown();
}

void FeatureTest::loaderRoundTrip()
{
    ModelLoader loader;
    const ModelLoadResult result = loader.loadResult(m_cubeFile);
    QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
    QVERIFY(result.node.valid());
    QCOMPARE(result.info.vertexCount, 36);
    QCOMPARE(countTriangles(result.node.get()), 12u);
    QVERIFY(FormatRegistry::isModel(m_cubeFile));
}

void FeatureTest::asyncLoader()
{
    AsyncModelLoader loader;
    QSignalSpy spy(&loader, &AsyncModelLoader::loadResultReady);
    loader.requestLoad(m_cubeFile);
    QTRY_VERIFY_WITH_TIMEOUT(spy.count() > 0, 15000);
    const ModelLoadResult result = spy.at(0).at(0).value<ModelLoadResult>();
    QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
    QVERIFY(result.node.valid());
}

void FeatureTest::widgetDisplayModes()
{
    RenderHarness h;
    QVERIFY(h.ready());
    QTest::qWait(200);

    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false);
    h.widget.setSceneData(cube.get());
    h.widget.fitToView();
    QTest::qWait(200);

    const QRgb bg = qRgb(51, 51, 64); // 默认清屏色 0.2/0.2/0.25
    const OSGWidget::DisplayMode modes[] = {
        OSGWidget::Solid, OSGWidget::Wireframe,
        OSGWidget::Points, OSGWidget::SolidAndWireframe
    };
    for (OSGWidget::DisplayMode mode : modes)
    {
        h.widget.setDisplayMode(mode);
        QCOMPARE(h.widget.displayMode(), mode);
        QTest::qWait(120);
        const QImage img = h.widget.grabFramebuffer();
        QVERIFY2(!img.isNull(), "grabFramebuffer 返回空图像");
        QVERIFY(img.width() >= 400 && img.height() >= 300);
        if (mode == OSGWidget::Solid || mode == OSGWidget::SolidAndWireframe)
            QVERIFY2(nonBackgroundPixels(img, bg) > 200, "实体模式看不到模型像素");
    }

    // 缩放与重置视图不应崩溃，且仍能渲染
    h.widget.setDisplayMode(OSGWidget::Solid);
    h.widget.resetCamera();
    QTest::qWait(120);
    QVERIFY(!h.widget.grabFramebuffer().isNull());
}

void FeatureTest::widgetLightingAndHandlers()
{
    RenderHarness h;
    QVERIFY(h.ready());
    QTest::qWait(150);
    h.widget.setSceneData(makeCubeGeode(false).get());
    h.widget.fitToView();
    QTest::qWait(150);

    // 光照 / 背景 / 双面
    h.widget.setLightEnabled(false);
    QVERIFY(!h.widget.isLightEnabled());
    h.widget.setLightEnabled(true);
    QVERIFY(h.widget.isLightEnabled());

    const osg::Vec4 bgIn(0.1f, 0.3f, 0.2f, 1.0f);
    h.widget.setBackgroundColor(bgIn);
    QCOMPARE(h.widget.backgroundColor(), bgIn);

    h.widget.setTwoSidedLighting(false);
    QVERIFY(!h.widget.isTwoSidedLighting());
    h.widget.setTwoSidedLighting(true);

    const osg::Vec4 lightPos(2.0f, -3.0f, 4.0f, 0.0f);
    h.widget.setLightPosition(lightPos);
    QCOMPARE(h.widget.lightPosition(), lightPos);

    h.widget.setAmbientColor(osg::Vec4(0.1f, 0.1f, 0.1f, 1.0f));
    h.widget.setDiffuseColor(osg::Vec4(0.9f, 0.9f, 0.9f, 1.0f));
    h.widget.setSpecularColor(osg::Vec4(0.5f, 0.5f, 0.5f, 1.0f));
    QCOMPARE(h.widget.ambientColor(), osg::Vec4(0.1f, 0.1f, 0.1f, 1.0f));

    // 自定义 Handler 开关已随旧接口移除，这里验证键盘事件仍可安全派发给
    // OSG 内置 handler（L/W/A/T 等快捷键不会崩溃、不影响后续渲染）
    h.widget.sendOSGKeyEvent('l');
    h.widget.sendOSGKeyEvent('w');
    h.widget.sendOSGKeyEvent('a');
    h.widget.sendOSGKeyEvent('t');
    QTest::qWait(120);
    QVERIFY(!h.widget.grabFramebuffer().isNull());
}

void FeatureTest::widgetSelection()
{
    RenderHarness h;
    QVERIFY(h.ready());
    QTest::qWait(150);

    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false);
    h.widget.setSceneData(cube.get());
    h.widget.fitToView();
    QTest::qWait(150);

    h.widget.selectNode(cube.get());
    QCOMPARE(h.widget.getSelectedNode(), static_cast<osg::Node*>(cube.get()));
    QTest::qWait(120);
    QVERIFY(!h.widget.grabFramebuffer().isNull());

    h.widget.clearSelection();
    QVERIFY(h.widget.getSelectedNode() == nullptr);
}

void FeatureTest::widgetPickingAndCursor()
{
    RenderHarness h;
    QVERIFY(h.ready());
    QTest::qWait(200);

    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false);
    h.widget.setSceneData(cube.get());

    // 回归点：Geode 继承 Group，但它的 children 语义是 Drawable 列表
    // （getNumDrawables()==getNumChildren()）。若把高亮覆盖层 Group 直接
    // addChild 进 Geode 根，IntersectionVisitor 会把 Group 当成 Drawable
    // 遍历而访问违例（悬停/点击即崩溃）。因此内容根必须是真正的 Group，
    // 模型本体作为它的子节点，覆盖层不得污染模型自身的 drawable 列表。
    osg::Node* content = h.widget.getSceneData();
    QVERIFY(content != nullptr);
    QVERIFY2(dynamic_cast<osg::Geode*>(content) == nullptr,
             "内容根仍是 Geode，覆盖层会混入 drawable 列表");
    auto* contentRoot = dynamic_cast<osg::Group*>(content);
    QVERIFY(contentRoot != nullptr);

    bool containsModel = false;
    for (unsigned i = 0; i < contentRoot->getNumChildren(); ++i)
    {
        if (contentRoot->getChild(i) == cube.get())
            containsModel = true;
    }
    QVERIFY2(containsModel, "模型节点未挂到内容根下");
    QCOMPARE(cube->getNumDrawables(), 1u);
    QVERIFY(dynamic_cast<osg::Geometry*>(cube->getDrawable(0)) != nullptr);

    // 内容根求交必须安全完成并命中模型（崩溃回归断言）
    {
        osg::ref_ptr<osgUtil::LineSegmentIntersector> is = new osgUtil::LineSegmentIntersector(
            osg::Vec3d(0, -10, 0), osg::Vec3d(0, 10, 0));
        osgUtil::IntersectionVisitor iv(is.get());
        iv.setTraversalMask(~OSGWidget::HIGHLIGHT_NODE_MASK);
        contentRoot->accept(iv);
        QVERIFY2(is->containsIntersections(), "内容根求交未命中模型");
    }

    h.widget.fitToView();
    QTest::qWait(250);

    osg::ref_ptr<osg::Node> picked;
    int pickCount = 0;
    connect(&h.widget, &OSGWidget::nodeClicked, this,
            [&](osg::Node* n) { picked = n; ++pickCount; });

    osg::Vec3 hovered;
    bool hoverValid = false;
    int hoverCount = 0;
    connect(&h.widget, &OSGWidget::cursorWorldPosition, this,
            [&](const osg::Vec3& p, bool ok) { hovered = p; hoverValid = ok; ++hoverCount; });

    const QPoint center(h.widget.width() / 2, h.widget.height() / 2);

    // 悬停：坐标必须实时上报，且命中正面（相机沿 -Y 看向 +Y，前表面 y=-1）
    QVERIFY2(hoverUntil(&h.widget, center, [&] { return hoverCount > 0; }),
             "悬停未上报光标坐标");
    QVERIFY2(hoverValid, "悬停未命中模型");
    QVERIFY2(std::abs(hovered.y() + 1.0f) < 0.2f, qPrintable(
        QStringLiteral("命中点 Y=%1，期望约 -1").arg(hovered.y())));
    QVERIFY(std::abs(hovered.x()) < 0.2f);
    QVERIFY(std::abs(hovered.z()) < 0.2f);

    // 点击拾取
    sendMouseClick(&h.widget, center);
    QTRY_VERIFY_WITH_TIMEOUT(pickCount > 0, 3000);
    QVERIFY2(picked.valid(), "点击未拾取到节点");
    QVERIFY(dynamic_cast<osg::Geode*>(picked.get()) != nullptr);
}

void FeatureTest::widgetCursorPrePostConsistency()
{
    RenderHarness h;
    QVERIFY(h.ready());
    QTest::qWait(200);

    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false);
    h.widget.setSceneData(cube.get());
    h.widget.fitToView();
    QTest::qWait(250);

    osg::Vec3 hovered;
    bool hoverValid = false;
    int hoverCount = 0;
    connect(&h.widget, &OSGWidget::cursorWorldPosition, this,
            [&](const osg::Vec3& p, bool ok) { hovered = p; hoverValid = ok; ++hoverCount; });

    const QPoint center(h.widget.width() / 2, h.widget.height() / 2);

    // 前处理状态
    QVERIFY(hoverUntil(&h.widget, center, [&] { return hoverCount > 0; }));
    QVERIFY(hoverValid);
    const osg::Vec3 preCoord = hovered;
    const int countBeforePost = hoverCount;

    // 开启后处理：模型内容会被挂到 RTT 相机下
    h.widget.ensurePostProcessInitialized();
    PostProcessManager* ppm = h.widget.postProcessManager();
    QVERIFY(ppm != nullptr);
    ppm->setEffectEnabled(PostProcessManager::EdgeDetection, true);
    h.widget.forcePostProcessRefresh();
    QTest::qWait(250);

    QVERIFY(hoverUntil(&h.widget, center, [&] { return hoverCount > countBeforePost; }));
    QVERIFY(hoverValid);
    const osg::Vec3 postCoord = hovered;

    // 回归点：后处理开启前后命中点必须一致（历史上曾因射线起点落在近平面
    // 导致首次命中背面，Y 符号相反）
    QVERIFY2(std::abs(preCoord.y() - postCoord.y()) < 0.05f, qPrintable(
        QStringLiteral("前后处理坐标不一致: pre Y=%1 post Y=%2")
            .arg(preCoord.y()).arg(postCoord.y())));
    QVERIFY(postCoord.y() < 0.0f);
    QVERIFY2((preCoord - postCoord).length() < 0.1f,
             qPrintable(QStringLiteral("pre=(%1,%2,%3) post=(%4,%5,%6)")
                            .arg(preCoord.x()).arg(preCoord.y()).arg(preCoord.z())
                            .arg(postCoord.x()).arg(postCoord.y()).arg(postCoord.z())));

    // 后处理开启时仍能拾取
    osg::ref_ptr<osg::Node> picked;
    int pickCount = 0;
    connect(&h.widget, &OSGWidget::nodeClicked, this,
            [&](osg::Node* n) { picked = n; ++pickCount; });
    sendMouseClick(&h.widget, center);
    QTRY_VERIFY_WITH_TIMEOUT(pickCount > 0, 3000);
    QVERIFY(picked.valid());

    ppm->setEffectEnabled(PostProcessManager::EdgeDetection, false);
    h.widget.forcePostProcessRefresh();
}

void FeatureTest::postProcessAllEffects()
{
    RenderHarness h;
    QVERIFY(h.ready());
    QTest::qWait(200);

    h.widget.setSceneData(makeCubeGeode(false).get());
    h.widget.fitToView();
    QTest::qWait(200);

    PostProcessManager* ppm = h.widget.postProcessManager();
    QVERIFY(ppm != nullptr);
    QVERIFY(!ppm->isInitialized());

    h.widget.ensurePostProcessInitialized();
    QTest::qWait(200);
    QVERIFY(ppm->isInitialized());
    QVERIFY(!ppm->hasEnabledEffects());

    // ---- 链装配断言：RTT 相机与后处理相机就位，模型内容挂到 RTT 下，
    // 主相机只保留两个虚拟相机节点，避免重复绘制。
    osgViewer::Viewer* viewer = h.widget.getViewer();
    QVERIFY(viewer != nullptr);
    auto* wrapper = dynamic_cast<osg::Group*>(viewer->getSceneData());
    QVERIFY(wrapper != nullptr);

    osg::Camera* rttCam  = findCameraByName(wrapper, "PostProcessRTT");
    osg::Camera* postCam = findCameraByName(wrapper, "PostProcessOverlay");
    QVERIFY2(rttCam != nullptr, "未创建 RTT 相机");
    QVERIFY2(postCam != nullptr, "未创建后处理相机");
    QCOMPARE(viewer->getCamera()->getCullMask(), 0x6u);
    QCOMPARE(rttCam->getNodeMask(), 0x2u);
    QCOMPARE(postCam->getNodeMask(), 0x4u);
    QVERIFY(h.widget.getSceneData() != nullptr);
    QCOMPARE(h.widget.getSceneData()->getNodeMask(), 0x1u);

    // 全屏 quad 必须装配好滤镜程序与 uEffectMask uniform
    QVERIFY(postCam->getNumChildren() > 0);
    osg::StateSet* quadSS = postCam->getChild(0)->getStateSet();
    QVERIFY(quadSS != nullptr);
    QVERIFY2(quadSS->getAttribute(osg::StateAttribute::PROGRAM) != nullptr,
             "全屏 quad 未装配滤镜程序");
    QCOMPARE(quadEffectMask(postCam), 0);

    // ---- 22 种效果逐一启用/调参/渲染/关闭，渲染不得失败
    // 注：QOpenGLWidget 与 OSG RTT 共用 FBO 时，grabFramebuffer 的内容
    // 可能滞后于本次绘制，因此这里验证的是状态机与渲染稳定性（每帧
    // 均可抓取），像素级效果由下方 uniform 断言保证已下发到渲染状态。
    for (int e = 0; e < PostProcessManager::EffectCount; ++e)
    {
        const auto effect = static_cast<PostProcessManager::Effect>(e);
        ppm->setEffectEnabled(effect, true);
        QVERIFY(ppm->isEffectEnabled(effect));
        QVERIFY(ppm->hasEnabledEffects());

        ppm->setEffectParam0(effect, 0.7f);
        ppm->setEffectParam1(effect, 0.3f);
        QCOMPARE(ppm->effectParam0(effect), 0.7f);
        QCOMPARE(ppm->effectParam1(effect), 0.3f);
        QCOMPARE(quadEffectMask(postCam), 1 << e);

        h.widget.forcePostProcessRefresh();
        h.widget.repaint();
        QTest::qWait(40);

        const QImage img = h.widget.grabFramebuffer();
        QVERIFY2(!img.isNull(), qPrintable(
            QStringLiteral("滤镜 %1 渲染得到空帧").arg(e)));

        ppm->setEffectEnabled(effect, false);
        QVERIFY(!ppm->isEffectEnabled(effect));
        QCOMPARE(quadEffectMask(postCam), 0);
    }
    QVERIFY(!ppm->hasEnabledEffects());

    // ---- 多个效果叠加时位掩码应为各效果位的或
    ppm->setEffectEnabled(PostProcessManager::EdgeDetection, true);
    ppm->setEffectEnabled(PostProcessManager::Invert, true);
    QCOMPARE(quadEffectMask(postCam),
             (1 << PostProcessManager::EdgeDetection) | (1 << PostProcessManager::Invert));
    h.widget.forcePostProcessRefresh();
    h.widget.repaint();
    QTest::qWait(60);
    QVERIFY(!h.widget.grabFramebuffer().isNull());

    ppm->setEffectEnabled(PostProcessManager::EdgeDetection, false);
    ppm->setEffectEnabled(PostProcessManager::Invert, false);
    QCOMPARE(quadEffectMask(postCam), 0);
    h.widget.forcePostProcessRefresh();

    // ---- 重建场景后后处理链应自动重建（保持已启用效果）
    ppm->setEffectEnabled(PostProcessManager::Grayscale, true);
    h.widget.forcePostProcessRefresh();
    h.widget.setSceneData(makeCubeGeode(false).get());
    QTest::qWait(200);
    QVERIFY(ppm->isInitialized());
    QVERIFY(ppm->isEffectEnabled(PostProcessManager::Grayscale));
    QVERIFY(!h.widget.grabFramebuffer().isNull());
    ppm->setEffectEnabled(PostProcessManager::Grayscale, false);
    h.widget.forcePostProcessRefresh();
}

void FeatureTest::preProcessAllEffects()
{
    osg::ref_ptr<osg::Group> root = new osg::Group;
    root->addChild(makeCubeGeode(false));

    PreProcessManager ppm;
    ppm.attach(root.get());
    QVERIFY(ppm.isAttached());

    for (int e = 0; e < PreProcessManager::EffectCount; ++e)
    {
        const auto effect = static_cast<PreProcessManager::Effect>(e);
        ppm.setEffectEnabled(effect, true);
        QVERIFY(ppm.isEffectEnabled(effect));
        QVERIFY(ppm.hasEnabledEffects());
        ppm.setEffectParam0(effect, 0.6f);
        ppm.setEffectParam1(effect, 0.4f);
        ppm.setEffectColor(effect, 1.0f, 0.5f, 0.25f);
        QCOMPARE(ppm.effectParam0(effect), 0.6f);

        ppm.updateTime(static_cast<float>(e) * 0.1f);
        ppm.setEffectEnabled(effect, false);
        QVERIFY(!ppm.isEffectEnabled(effect));
    }

    QVERIFY(!ppm.hasEnabledEffects());
    ppm.detach();
    QVERIFY(!ppm.isAttached());
}

void FeatureTest::materialPreviewWidget()
{
    MaterialPreviewWidget preview;
    preview.resize(180, 180);
    preview.move(60, 60);
    preview.show();
    QVERIFY(QTest::qWaitForWindowExposed(&preview, 5000));
    QTest::qWait(150);

    preview.setDiffuseColor(QColor(220, 60, 60));
    preview.setSpecularColor(Qt::white);
    preview.setShininess(96.0f);
    preview.setOpacity(0.85f);
    preview.setTwoSided(true);
    preview.setEmissiveColor(QColor(0, 0, 120), 0.5f);
    QTest::qWait(150);

    const QImage img = preview.grabFramebuffer();
    QVERIFY(!img.isNull());
    QVERIFY(img.width() >= 150);

    // 中心区域应当有球体像素（与四角背景色不同）
    const QRgb bg = img.pixel(2, 2);
    QVERIFY2(nonBackgroundPixels(img, bg, 12) > 200,
             "预览球没有绘制出可见球体");

    // --- 颜色必须真实反映到球体上（回归：GL_COLOR_MATERIAL 会把球体固定为白色）
    preview.setEmissiveColor(Qt::black, 0.0f);
    preview.setSpecularColor(Qt::black);
    preview.setOpacity(1.0f);
    preview.setTwoSided(false);
    preview.setDiffuseColor(QColor(230, 40, 40));
    QTest::qWait(150);
    const QImage redImg = preview.grabFramebuffer();
    QVERIFY(!redImg.isNull());
    const QRgb redCenter = redImg.pixel(redImg.width() / 2, redImg.height() / 2);
    QVERIFY2(qRed(redCenter) > qGreen(redCenter) + 20 &&
                 qRed(redCenter) > qBlue(redCenter) + 20,
             qPrintable(QStringLiteral("预览球未反映红色漫反射：center=(%1,%2,%3)")
                            .arg(qRed(redCenter)).arg(qGreen(redCenter)).arg(qBlue(redCenter))));

    preview.setDiffuseColor(QColor(30, 60, 220));
    QTest::qWait(150);
    const QImage blueImg = preview.grabFramebuffer();
    QVERIFY(!blueImg.isNull());
    const QRgb blueCenter = blueImg.pixel(blueImg.width() / 2, blueImg.height() / 2);
    QVERIFY2(qBlue(blueCenter) > qRed(blueCenter) + 20,
             qPrintable(QStringLiteral("切换蓝色后预览球未变化：center=(%1,%2,%3)")
                            .arg(qRed(blueCenter)).arg(qGreen(blueCenter)).arg(qBlue(blueCenter))));
}

void FeatureTest::imageViewerWidget()
{
    // 生成一张渐变 PNG 作为输入
    QImage source(64, 48, QImage::Format_RGB32);
    for (int y = 0; y < source.height(); ++y)
        for (int x = 0; x < source.width(); ++x)
            source.setPixel(x, y, qRgb(x * 4, y * 5, 128));
    const QString png = QDir(m_tmp.path()).filePath(QStringLiteral("viewer_input.png"));
    QVERIFY(source.save(png));

    osg::ref_ptr<osg::Image> image = osgDB::readImageFile(png.toStdString());
    QVERIFY(image.valid());

    ImageViewerWidget viewer;
    viewer.resize(360, 280);
    viewer.move(80, 80);
    viewer.show();
    QVERIFY(QTest::qWaitForWindowExposed(&viewer, 5000));
    viewer.loadImage(image.get(), png);
    QCOMPARE(viewer.imageWidth(), 64);
    QCOMPARE(viewer.imageHeight(), 48);

    QTest::qWait(200);
    const QImage frame = viewer.grabFramebuffer();
    QVERIFY(!frame.isNull());
    QVERIFY(frame.width() >= 300);

    viewer.clearImage();
    QCOMPARE(viewer.imageWidth(), 0);
}

void FeatureTest::vectorViewerWidget()
{
    GdalVectorData data;
    data.filePath = QStringLiteral("memory://test");
    data.format = QStringLiteral("Memory");
    data.geomType = QStringLiteral("Polygon");
    data.featureCount = 1;
    data.displayedCount = 1;
    data.layerCount = 1;
    data.minX = 0; data.minY = 0; data.maxX = 10; data.maxY = 10;

    GdalFeature feature;
    QPolygonF ring;
    ring << QPointF(1, 1) << QPointF(9, 1) << QPointF(9, 9) << QPointF(1, 9) << QPointF(1, 1);
    feature.rings.append(ring);
    feature.fid = 0;
    feature.geometryType = QStringLiteral("Polygon");
    data.features.append(feature);

    VectorViewerWidget viewer;
    viewer.resize(400, 320);
    viewer.move(100, 100);
    viewer.show();
    QVERIFY(QTest::qWaitForWindowExposed(&viewer, 5000));
    viewer.loadData(&data);
    QTest::qWait(150);

    const QImage shot = viewer.grab().toImage();
    QVERIFY(!shot.isNull());
    QVERIFY2(nonBackgroundPixels(shot, shot.pixel(2, 2), 10) > 100,
             "矢量多边形未绘制");

    int hoverCount = 0;
    connect(&viewer, &VectorViewerWidget::featureHovered, this,
            [&](int) { ++hoverCount; });
    const QPoint vcenter(viewer.width() / 2, viewer.height() / 2);
    QVERIFY2(hoverUntil(&viewer, vcenter, [&] { return hoverCount > 0; }),
             "矢量要素悬停未上报");

    viewer.clearData();
}

void FeatureTest::nodeEditorMeshOps()
{
    QUndoStack stack;
    OSGWidget widget;                    // 面板构造需要，但不参与渲染
    NodeEditorDock dock(&widget, &stack);

    // 用带平移的父节点包裹立方体，使“居中/落地”有实际位移
    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::MatrixTransform> mt = new osg::MatrixTransform(osg::Matrix::translate(3.0, 4.0, 5.0));
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(true, true, true);
    mt->addChild(cube.get());
    root->addChild(mt.get());
    widget.setSceneData(root.get());
    dock.setNode(cube.get());

    auto* centerBtn = dock.findChild<QPushButton*>(QStringLiteral("btnCenterModel"));
    auto* groundBtn = dock.findChild<QPushButton*>(QStringLiteral("btnGroundModel"));
    auto* flipBtn = dock.findChild<QPushButton*>(QStringLiteral("btnFlipNormals"));
    auto* mergeBtn = dock.findChild<QPushButton*>(QStringLiteral("btnMergeVertices"));
    auto* normalsBtn = dock.findChild<QPushButton*>(QStringLiteral("btnRecomputeNormals"));
    QVERIFY(centerBtn && groundBtn && flipBtn && mergeBtn && normalsBtn);

    // --- 居中到原点 ---
    {
        const osg::BoundingBox before = worldBounds(dock.getCurrentNode());
        QVERIFY(before.valid());
        QVERIFY(std::abs(before.center().x() - 3.0f) < 1e-4f);

        const int indexBefore = stack.index();
        centerBtn->click();
        QVERIFY2(stack.index() > indexBefore, "居中操作未写入撤销历史");

        const osg::BoundingBox after = worldBounds(dock.getCurrentNode());
        QVERIFY2(after.center().length() < 1e-3f, qPrintable(
            QStringLiteral("居中后包围盒中心=(%1,%2,%3)")
                .arg(after.center().x()).arg(after.center().y()).arg(after.center().z())));

        stack.undo();
        const osg::BoundingBox undone = worldBounds(dock.getCurrentNode());
        QVERIFY(std::abs(undone.center().x() - 3.0f) < 1e-3f);
        stack.redo();
        QVERIFY(worldBounds(dock.getCurrentNode()).center().length() < 1e-3f);
        stack.undo();
    }

    // --- 落地到地面（Z=0）---
    {
        const int indexBefore = stack.index();
        groundBtn->click();
        QVERIFY(stack.index() > indexBefore);
        const osg::BoundingBox after = worldBounds(dock.getCurrentNode());
        QVERIFY2(std::abs(after.zMin()) < 1e-3f, qPrintable(
            QStringLiteral("落地后 zMin=%1").arg(after.zMin())));
        stack.undo();
        QVERIFY(std::abs(worldBounds(dock.getCurrentNode()).zMin() - 4.0f) < 1e-3f);
    }

    // --- 翻转法线 ---
    {
        auto readFirstNormal = [&]() -> osg::Vec3 {
            osg::Geode* g = dynamic_cast<osg::Geode*>(dock.getCurrentNode());
            if (!g) g = cube.get();
            auto* geom = dynamic_cast<osg::Geometry*>(g->getDrawable(0));
            auto* normals = geom ? dynamic_cast<osg::Vec3Array*>(geom->getNormalArray()) : nullptr;
            return normals && !normals->empty() ? (*normals)[0] : osg::Vec3();
        };

        const osg::Vec3 before = readFirstNormal();
        QVERIFY(before.length2() > 0.5f);

        const int indexBefore = stack.index();
        flipBtn->click();
        QVERIFY(stack.index() > indexBefore);
        const osg::Vec3 flipped = readFirstNormal();
        QVERIFY2((flipped + before).length() < 1e-4f,
                 qPrintable(QStringLiteral("翻转后法线=%1,%2,%3")
                                .arg(flipped.x()).arg(flipped.y()).arg(flipped.z())));

        stack.undo();
        const osg::Vec3 restored = readFirstNormal();
        QVERIFY((restored - before).length() < 1e-4f);
        stack.redo();
        stack.undo();
    }

    // --- 合并重合顶点 ---
    {
        const unsigned before = countVertices(dock.getCurrentNode());
        QCOMPARE(before, 36u);

        const int indexBefore = stack.index();
        mergeBtn->click();
        QVERIFY(stack.index() > indexBefore);
        const unsigned after = countVertices(dock.getCurrentNode());
        QVERIFY2(after < before, qPrintable(
            QStringLiteral("合并后顶点数 %1 未减少（合并前 %2）").arg(after).arg(before)));

        stack.undo();
        QCOMPARE(countVertices(dock.getCurrentNode()), 36u);
    }

    // --- 重建法线 ---
    {
        const int indexBefore = stack.index();
        normalsBtn->click();
        QVERIFY(stack.index() > indexBefore);

        osg::Geode* g = dynamic_cast<osg::Geode*>(dock.getCurrentNode());
        if (!g) g = cube.get();
        auto* geom = dynamic_cast<osg::Geometry*>(g->getDrawable(0));
        QVERIFY(geom != nullptr);
        QVERIFY(geom->getNormalArray() != nullptr);
        QCOMPARE(geom->getNormalArray()->getNumElements(),
                 geom->getVertexArray()->getNumElements());

        stack.undo();
    }

    // --- 网格简化 ---
    {
        auto* ratioSpin = dock.findChild<QSpinBox*>(QStringLiteral("spinSimplifyRatio"));
        auto* applyBtn = dock.findChild<QPushButton*>(QStringLiteral("btnSimplifyApply"));
        QVERIFY(ratioSpin && applyBtn);

        const unsigned trianglesBefore = countTriangles(dock.getCurrentNode());
        QVERIFY(trianglesBefore >= 12u);

        ratioSpin->setValue(50);
        QCOMPARE(ratioSpin->value(), 50);
        const int indexBefore = stack.index();
        applyBtn->click();
        QVERIFY2(stack.index() > indexBefore, "简化操作未写入撤销历史");

        const unsigned trianglesAfter = countTriangles(dock.getCurrentNode());
        QVERIFY2(trianglesAfter < trianglesBefore, qPrintable(
            QStringLiteral("简化后三角形数 %1 未减少（简化前 %2）")
                .arg(trianglesAfter).arg(trianglesBefore)));

        stack.undo();
        QVERIFY(countTriangles(dock.getCurrentNode()) >= trianglesBefore);
        ratioSpin->setValue(100);
    }

    // 关闭面板时不应崩溃
    dock.setNode(nullptr);
    QVERIFY(dock.getCurrentNode() == nullptr);
}

void FeatureTest::nodeEditorTextureUv()
{
    QUndoStack stack;
    OSGWidget widget;
    NodeEditorDock dock(&widget, &stack);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false, true, true);

    // 附一张 2x2 贴图，纹理面板才有可编辑目标
    osg::ref_ptr<osg::Image> image = new osg::Image;
    image->allocateImage(2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE);
    for (int i = 0; i < 2 * 2; ++i)
    {
        unsigned char* px = image->data() + i * 4;
        px[0] = 255; px[1] = static_cast<unsigned char>(i * 60); px[2] = 0; px[3] = 255;
    }
    osg::ref_ptr<osg::Texture2D> tex = new osg::Texture2D(image.get());
    auto* geom = dynamic_cast<osg::Geometry*>(cube->getDrawable(0));
    geom->getOrCreateStateSet()->setTextureAttributeAndModes(0, tex.get());

    root->addChild(cube.get());
    widget.setSceneData(root.get());
    dock.setNode(cube.get());

    auto* scaleU = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinTextureScaleU"));
    auto* scaleV = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinTextureScaleV"));
    auto* offsetU = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinTextureOffsetU"));
    auto* offsetV = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinTextureOffsetV"));
    QVERIFY(scaleU && scaleV && offsetU && offsetV);

    auto* uvArray = dynamic_cast<osg::Vec2Array*>(geom->getTexCoordArray(0));
    QVERIFY(uvArray != nullptr);
    const osg::Vec2 original = (*uvArray)[0];
    const std::size_t originalSize = uvArray->size();

    // UV 值在 editingFinished（回车/失焦）时才提交，模拟用户回车确认
    scaleU->setValue(2.0);
    QTest::keyClick(scaleU, Qt::Key_Return);
    scaleV->setValue(0.5);
    QTest::keyClick(scaleV, Qt::Key_Return);
    offsetU->setValue(0.25);
    QTest::keyClick(offsetU, Qt::Key_Return);
    offsetV->setValue(-0.1);
    QTest::keyClick(offsetV, Qt::Key_Return);

    // 每次提交生成一条 UVTransformCommand，供撤销/重做还原 UV 数组
    QCOMPARE(stack.count(), 4);

    auto* edited = dynamic_cast<osg::Vec2Array*>(geom->getTexCoordArray(0));
    QVERIFY(edited != nullptr);
    QCOMPARE(edited->size(), originalSize);
    QVERIFY2(std::abs((*edited)[0].x() - (original.x() * 2.0f + 0.25f)) < 1e-4f,
             qPrintable(QStringLiteral("U=%1 期望 %2")
                            .arg((*edited)[0].x()).arg(original.x() * 2.0f + 0.25f)));
    QVERIFY2(std::abs((*edited)[0].y() - (original.y() * 0.5f - 0.1f)) < 1e-4f,
             qPrintable(QStringLiteral("V=%1 期望 %2")
                            .arg((*edited)[0].y()).arg(original.y() * 0.5f - 0.1f)));

    // 恢复恒等变换后必须精确还原原始 UV
    scaleU->setValue(1.0);
    QTest::keyClick(scaleU, Qt::Key_Return);
    scaleV->setValue(1.0);
    QTest::keyClick(scaleV, Qt::Key_Return);
    offsetU->setValue(0.0);
    QTest::keyClick(offsetU, Qt::Key_Return);
    offsetV->setValue(0.0);
    QTest::keyClick(offsetV, Qt::Key_Return);

    auto* restored = dynamic_cast<osg::Vec2Array*>(geom->getTexCoordArray(0));
    QVERIFY(restored != nullptr);
    QVERIFY2(((*restored)[0] - original).length() < 1e-5f,
             qPrintable(QStringLiteral("恢复后 UV=(%1,%2) 原始=(%3,%4)")
                            .arg((*restored)[0].x()).arg((*restored)[0].y())
                            .arg(original.x()).arg(original.y())));

    // 逐条撤销 4 次恢复提交后，UV 回到首次提交（2x/0.5/0.25/-0.1）后的状态
    stack.undo();
    stack.undo();
    stack.undo();
    stack.undo();
    auto* undone = dynamic_cast<osg::Vec2Array*>(geom->getTexCoordArray(0));
    QVERIFY(undone != nullptr);
    QVERIFY2(std::abs((*undone)[0].x() - (original.x() * 2.0f + 0.25f)) < 1e-4f,
             qPrintable(QStringLiteral("undo 后 U=%1 期望 %2")
                            .arg((*undone)[0].x()).arg(original.x() * 2.0f + 0.25f)));
    QVERIFY2(std::abs((*undone)[0].y() - (original.y() * 0.5f - 0.1f)) < 1e-4f,
             qPrintable(QStringLiteral("undo 后 V=%1 期望 %2")
                            .arg((*undone)[0].y()).arg(original.y() * 0.5f - 0.1f)));

    // undo 后面板同步显示已恢复的实际状态（缩放与偏移分离，不残留提交前的控件值）
    QVERIFY2(std::abs(scaleU->value() - 2.0) < 1e-3,
             qPrintable(QStringLiteral("undo 后 scaleU=%1 期望 2.0").arg(scaleU->value())));
    QVERIFY2(std::abs(scaleV->value() - 0.5) < 1e-3,
             qPrintable(QStringLiteral("undo 后 scaleV=%1 期望 0.5").arg(scaleV->value())));
    QVERIFY2(std::abs(offsetU->value() - 0.25) < 1e-3,
             qPrintable(QStringLiteral("undo 后 offsetU=%1 期望 0.25").arg(offsetU->value())));
    QVERIFY2(std::abs(offsetV->value() + 0.1) < 1e-3,
             qPrintable(QStringLiteral("undo 后 offsetV=%1 期望 -0.1").arg(offsetV->value())));

    // undo 后 no-op 缓存失效：重新提交恒等值必须再次生效并还原原始 UV
    scaleU->setValue(1.0);
    scaleV->setValue(1.0);
    offsetU->setValue(0.0);
    offsetV->setValue(0.0);
    QTest::keyClick(scaleU, Qt::Key_Return);
    auto* resubmitted = dynamic_cast<osg::Vec2Array*>(geom->getTexCoordArray(0));
    QVERIFY(resubmitted != nullptr);
    QVERIFY2(((*resubmitted)[0] - original).length() < 1e-5f,
             qPrintable(QStringLiteral("重提交后 UV=(%1,%2) 原始=(%3,%4)")
                            .arg((*resubmitted)[0].x()).arg((*resubmitted)[0].y())
                            .arg(original.x()).arg(original.y())));
}

// A1：编辑目标门控 —— 未显式选中节点时禁用节点级页签并自动停到场景页，
// 选中后恢复启用；目标标签始终反映当前编辑对象。
void FeatureTest::nodeEditorTabGating()
{
    QUndoStack stack;
    OSGWidget widget;
    NodeEditorDock dock(&widget, &stack);

    QTabWidget* tabs = dock.findChild<QTabWidget*>();
    QLabel* targetLabel = dock.findChild<QLabel*>(QStringLiteral("lblEditTarget"));
    QVERIFY(tabs && targetLabel);
    QCOMPARE(tabs->count(), 5);

    // 构造即门控：无场景、无选中 → 节点级页签禁用并停在场景页
    QVERIFY(!tabs->isTabEnabled(0));
    QVERIFY(!tabs->isTabEnabled(1));
    QVERIFY(!tabs->isTabEnabled(2));
    QVERIFY(!tabs->isTabEnabled(3));
    QVERIFY(tabs->isTabEnabled(4));
    QCOMPARE(tabs->currentIndex(), 4);
    QVERIFY(targetLabel->text().isEmpty());

    // 有场景但未选中：提示选择节点，页签仍禁用
    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(true);
    root->addChild(cube.get());
    widget.setSceneData(root.get());
    dock.syncFromNode();
    QVERIFY(!tabs->isTabEnabled(0));
    QCOMPARE(tabs->currentIndex(), 4);
    QVERIFY2(!targetLabel->text().isEmpty(), "未选中时应显示选择提示");

    // 选中节点：页签启用，目标标签显示编辑对象（类名与语言无关）
    dock.setNode(cube.get());
    QVERIFY(tabs->isTabEnabled(0));
    QVERIFY(tabs->isTabEnabled(1));
    QVERIFY(tabs->isTabEnabled(2));
    QVERIFY(tabs->isTabEnabled(3));
    QVERIFY2(targetLabel->text().contains(QString::fromLatin1(cube->className())),
             qPrintable(QStringLiteral("目标标签文本: %1").arg(targetLabel->text())));

    // 清空选择：回到门控状态
    dock.setNode(nullptr);
    QVERIFY(!tabs->isTabEnabled(0));
    QCOMPARE(tabs->currentIndex(), 4);
}

// B1/A4：变换实时预览 + 防抖合并提交 + no-op 抑制 + 自动包裹宏命令撤销。
void FeatureTest::nodeEditorTransformPreviewCommit()
{
    QUndoStack stack;
    OSGWidget widget;
    NodeEditorDock dock(&widget, &stack);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::MatrixTransform> mt = new osg::MatrixTransform;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(true);
    mt->addChild(cube.get());
    root->addChild(mt.get());
    widget.setSceneData(root.get());
    dock.setNode(cube.get());

    auto* posX = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinPosX"));
    auto* posY = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinPosY"));
    QVERIFY(posX && posY);

    // --- B1：valueChanged 实时预览（就地生效，无撤销记录）---
    posX->setValue(1.5);
    QVERIFY2((mt->getMatrix().getTrans() - osg::Vec3d(1.5, 0.0, 0.0)).length() < 1e-9,
             "实时预览未立即生效");
    QCOMPARE(stack.count(), 0);

    // 连续修改沿用同一快照
    posY->setValue(-2.0);
    QVERIFY2((mt->getMatrix().getTrans() - osg::Vec3d(1.5, -2.0, 0.0)).length() < 1e-9,
             "连续修改未合并到同一预览");

    // --- 防抖提交：300ms 后自动合并为一条撤销命令 ---
    QTest::qWait(450);
    QCOMPARE(stack.count(), 1);
    QCOMPARE(stack.index(), 1);
    QVERIFY2((mt->getMatrix().getTrans() - osg::Vec3d(1.5, -2.0, 0.0)).length() < 1e-9,
             "提交后矩阵与预览不一致");

    // --- 撤销：矩阵还原，面板同步显示实际值（而非提交前的陈旧控件值）---
    stack.undo();
    QVERIFY2(mt->getMatrix().isIdentity(), "撤销未还原矩阵");
    QCOMPARE(posX->value(), 0.0);
    QCOMPARE(posY->value(), 0.0);

    // --- 重做 ---
    stack.redo();
    QVERIFY2((mt->getMatrix().getTrans() - osg::Vec3d(1.5, -2.0, 0.0)).length() < 1e-9,
             "重做未恢复矩阵");
    QCOMPARE(posX->value(), 1.5);
    QCOMPARE(posY->value(), -2.0);
    stack.undo();
    QCOMPARE(posX->value(), 0.0);

    // --- no-op 抑制：预览期间改回原值，防抖提交不产生新命令 ---
    posX->setValue(2.0);
    QVERIFY2((mt->getMatrix().getTrans() - osg::Vec3d(2.0, 0.0, 0.0)).length() < 1e-9,
             "no-op 流程第一步预览未生效");
    posX->setValue(0.0);
    QVERIFY2(mt->getMatrix().isIdentity(), "no-op 流程改回原值未还原预览");
    QTest::qWait(450);
    QCOMPARE(stack.count(), 1);
    QVERIFY2(mt->getMatrix().isIdentity(), "no-op 提交后矩阵被改动");

    // --- A4：无变换父节点时自动包裹，一次撤销完整还原包裹+变换 ---
    {
        QUndoStack stack2;
        OSGWidget widget2;
        NodeEditorDock dock2(&widget2, &stack2);

        osg::ref_ptr<osg::Group> root2 = new osg::Group;
        osg::ref_ptr<osg::Geode> cube2 = makeCubeGeode(true);
        root2->addChild(cube2.get());
        widget2.setSceneData(root2.get());
        dock2.setNode(cube2.get());

        auto* posX2 = dock2.findChild<QDoubleSpinBox*>(QStringLiteral("spinPosX"));
        QVERIFY(posX2);

        posX2->setValue(1.5);
        QTest::qWait(450);

        QCOMPARE(stack2.count(), 1);
        auto* wrapper = dynamic_cast<osg::MatrixTransform*>(root2->getChild(0));
        QVERIFY2(wrapper != nullptr, "自动包裹未插入 MatrixTransform");
        QVERIFY(wrapper->getChild(0) == cube2.get());
        QVERIFY(dock2.getCurrentNode() == wrapper);
        QVERIFY2(std::abs(worldBounds(cube2.get()).center().x() - 1.5) < 1e-4,
                 "包裹变换未生效");

        // 一次撤销完整还原包裹 + 变换，编辑目标回退到原始节点
        stack2.undo();
        QVERIFY2(root2->getChild(0) == cube2.get(), "撤销后包裹层残留");
        QVERIFY2(dock2.getCurrentNode() == cube2.get(), "撤销后编辑目标未回退到原始节点");
        QVERIFY2(std::abs(worldBounds(cube2.get()).center().x()) < 1e-4,
                 "撤销后变换残留");
        QCOMPARE(posX2->value(), 0.0);
    }
}

// B2/A5：材质作用域 + 共享 StateSet 写时复制 + no-op 抑制。
void FeatureTest::nodeEditorMaterialScopeCow()
{
    QUndoStack stack;
    OSGWidget widget;
    NodeEditorDock dock(&widget, &stack);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> g1 = makeCubeGeode(true);
    osg::ref_ptr<osg::Geode> g2 = makeCubeGeode(true);
    osg::ref_ptr<osg::StateSet> sharedSS = new osg::StateSet;
    osg::ref_ptr<osg::Material> mat = new osg::Material;
    mat->setShininess(osg::Material::FRONT_AND_BACK, 10.0f);
    sharedSS->setAttributeAndModes(mat.get(), osg::StateAttribute::ON);
    g1->setStateSet(sharedSS.get());
    g2->setStateSet(sharedSS.get());
    root->addChild(g1.get());
    root->addChild(g2.get());
    widget.setSceneData(root.get());
    dock.setNode(g1.get());

    auto* shininess = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinShininess"));
    auto* scopeCombo = dock.findChild<QComboBox*>(QStringLiteral("comboMaterialScope"));
    QVERIFY(shininess && scopeCombo);
    QCOMPARE(shininess->value(), 10.0);

    auto shininessOf = [](osg::Node* n) -> float {
        osg::StateSet* ss = n->getStateSet();
        auto* m = ss ? dynamic_cast<osg::Material*>(ss->getAttribute(osg::StateAttribute::MATERIAL)) : nullptr;
        return m ? m->getShininess(osg::Material::FRONT) : -1.0f;
    };

    // --- 仅此节点：写时复制隔离兄弟节点 ---
    QCOMPARE(scopeCombo->currentIndex(), 0);
    shininess->setValue(60.0);
    QVERIFY2(g1->getStateSet() != sharedSS.get(), "预览阶段未写时复制");
    QVERIFY2(g2->getStateSet() == sharedSS.get(), "兄弟节点的共享 StateSet 被替换");
    QVERIFY2(shininessOf(g2.get()) == 10.0f, "兄弟节点材质被牵连修改");
    QCOMPARE(stack.count(), 0);  // 实时预览不产生撤销记录

    QTest::qWait(450);  // 防抖提交
    QCOMPARE(stack.count(), 1);
    QVERIFY(shininessOf(g1.get()) == 60.0f);
    QVERIFY(shininessOf(g2.get()) == 10.0f);

    // 撤销：恢复共享引用（兄弟节点不受影响）
    stack.undo();
    QVERIFY2(g1->getStateSet() == sharedSS.get(), "撤销后未恢复共享 StateSet 引用");
    QVERIFY(shininessOf(g1.get()) == 10.0f);
    QCOMPARE(stack.count(), 1);
    QCOMPARE(stack.index(), 0);

    // --- 整个子树：根（自带材质）+ 两个叶子统一修改，一条宏命令 ---
    // 注意：undo 后重新提交属于新操作序列，QUndoStack 按标准语义丢弃
    // index 之后的 redo 分支（旧命令被新宏命令替代），count 不叠加
    osg::ref_ptr<osg::StateSet> rootSS = new osg::StateSet;
    osg::ref_ptr<osg::Material> rootMat = new osg::Material;
    rootMat->setShininess(osg::Material::FRONT_AND_BACK, 10.0f);
    rootSS->setAttributeAndModes(rootMat.get(), osg::StateAttribute::ON);
    root->setStateSet(rootSS.get());
    dock.setNode(root.get());
    scopeCombo->setCurrentIndex(1);
    shininess->setValue(77.0);
    QTest::qWait(450);
    QCOMPARE(stack.count(), 1);
    QCOMPARE(stack.index(), 1);
    QVERIFY(shininessOf(root.get()) == 77.0f);
    QVERIFY(shininessOf(g1.get()) == 77.0f);
    QVERIFY(shininessOf(g2.get()) == 77.0f);

    stack.undo();
    QVERIFY(shininessOf(root.get()) == 10.0f);
    QVERIFY(g1->getStateSet() == sharedSS.get());
    QVERIFY(g2->getStateSet() == sharedSS.get());
    QCOMPARE(shininess->value(), 10.0);  // 面板同步根节点的已恢复状态

    // --- no-op 抑制：预览期间改回原值不产生新命令 ---
    shininess->setValue(77.0);
    shininess->setValue(10.0);
    QTest::qWait(450);
    QCOMPARE(stack.count(), 1);
    QVERIFY(g1->getStateSet() == sharedSS.get());
    QVERIFY(g2->getStateSet() == sharedSS.get());
    QVERIFY(shininessOf(g1.get()) == 10.0f);
}

// A5：材质 UI 只读刷新不得凭空创建/修改 StateSet。
void FeatureTest::nodeEditorMaterialNoSideEffects()
{
    QUndoStack stack;
    OSGWidget widget;
    NodeEditorDock dock(&widget, &stack);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(true);
    root->addChild(cube.get());
    widget.setSceneData(root.get());
    dock.setNode(cube.get());

    // 无 StateSet 的节点：刷新 UI 不得凭空创建 StateSet
    QVERIFY(cube->getStateSet() == nullptr);
    dock.syncFromNode();
    QVERIFY(cube->getStateSet() == nullptr);

    // 带材质的节点：刷新后 StateSet 指针与材质值保持不变
    osg::ref_ptr<osg::Geode> cube2 = makeCubeGeode(true);
    osg::ref_ptr<osg::StateSet> ss = new osg::StateSet;
    osg::ref_ptr<osg::Material> mat = new osg::Material;
    mat->setShininess(osg::Material::FRONT_AND_BACK, 25.0f);
    ss->setAttributeAndModes(mat.get(), osg::StateAttribute::ON);
    cube2->setStateSet(ss.get());
    root->addChild(cube2.get());
    dock.setNode(cube2.get());

    auto* shininess = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinShininess"));
    QVERIFY(shininess);
    QCOMPARE(shininess->value(), 25.0);
    QVERIFY(cube2->getStateSet() == ss.get());
    auto* m2 = dynamic_cast<osg::Material*>(ss->getAttribute(osg::StateAttribute::MATERIAL));
    QVERIFY(m2);
    QVERIFY(m2->getShininess(osg::Material::FRONT) == 25.0f);

    dock.syncFromNode();
    QVERIFY(cube2->getStateSet() == ss.get());
    QVERIFY(m2->getShininess(osg::Material::FRONT) == 25.0f);
    QCOMPARE(shininess->value(), 25.0);

    dock.setNode(nullptr);
    QVERIFY(dock.getCurrentNode() == nullptr);
}

// A3：场景树重建时保持用户展开状态与选中项。
void FeatureTest::nodeEditorSceneTreeStateRestore()
{
    SceneTreeDock dock;
    QTreeView* tree = dock.findChild<QTreeView*>();
    QVERIFY(tree);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Group> g1 = new osg::Group;
    osg::ref_ptr<osg::Geode> g1a = makeCubeGeode(true);
    osg::ref_ptr<osg::Geode> g1b = makeCubeGeode(true);
    osg::ref_ptr<osg::Geode> g2 = makeCubeGeode(true);
    g1->addChild(g1a.get());
    g1->addChild(g1b.get());
    root->addChild(g1.get());
    root->addChild(g2.get());

    dock.updateTree(root.get());

    auto findIndex = [tree](osg::Node* target) -> QModelIndex {
        std::function<QModelIndex(const QModelIndex&)> walk =
            [&](const QModelIndex& parent) -> QModelIndex {
                for (int r = 0; r < tree->model()->rowCount(parent); ++r)
                {
                    const QModelIndex idx = tree->model()->index(r, 0, parent);
                    if (idx.data(Qt::UserRole).value<quintptr>() ==
                        reinterpret_cast<quintptr>(target))
                        return idx;
                    const QModelIndex sub = walk(idx);
                    if (sub.isValid()) return sub;
                }
                return {};
            };
        return walk({});
    };

    // 首次加载默认展开三层
    QVERIFY(tree->isExpanded(findIndex(root.get())));
    QVERIFY(tree->isExpanded(findIndex(g1.get())));

    // 用户折叠 g1 并选中 g2
    tree->collapse(findIndex(g1.get()));
    dock.selectNode(g2.get());
    QVERIFY(!tree->isExpanded(findIndex(g1.get())));
    QCOMPARE(tree->currentIndex().data(Qt::UserRole).value<quintptr>(),
             reinterpret_cast<quintptr>(g2.get()));

    // 结构变化后重建：折叠与选中状态保持
    osg::ref_ptr<osg::MatrixTransform> mt = new osg::MatrixTransform;
    root->addChild(mt.get());
    dock.updateTree(root.get());
    QVERIFY2(!tree->isExpanded(findIndex(g1.get())), "重建后折叠状态丢失");
    QCOMPARE(tree->currentIndex().data(Qt::UserRole).value<quintptr>(),
             reinterpret_cast<quintptr>(g2.get()));

    // 手动展开后重建：展开状态保持
    tree->expand(findIndex(g1.get()));
    dock.updateTree(root.get());
    QVERIFY(tree->isExpanded(findIndex(g1.get())));
    QCOMPARE(tree->currentIndex().data(Qt::UserRole).value<quintptr>(),
             reinterpret_cast<quintptr>(g2.get()));

    dock.clearTree();
    QCOMPARE(tree->model()->rowCount(), 0);
}

// B3：法线重建折痕角阈值 —— 180° 全平滑，0° 保留硬边（顶点数更多）。
void FeatureTest::nodeEditorCreaseAngle()
{
    QUndoStack stack;
    OSGWidget widget;
    NodeEditorDock dock(&widget, &stack);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(true, true);
    root->addChild(cube.get());
    widget.setSceneData(root.get());
    dock.setNode(cube.get());

    auto* creaseSpin = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinCreaseAngle"));
    auto* normalsBtn = dock.findChild<QPushButton*>(QStringLiteral("btnRecomputeNormals"));
    QVERIFY(creaseSpin && normalsBtn);
    QCOMPARE(creaseSpin->minimum(), 0.0);
    QCOMPARE(creaseSpin->maximum(), 180.0);
    QCOMPARE(creaseSpin->value(), 180.0);

    // 180°（默认）：焊接重合顶点后全平滑
    unsigned smoothVerts = 0;
    {
        const int indexBefore = stack.index();
        normalsBtn->click();
        QVERIFY(stack.index() > indexBefore);
        smoothVerts = countVertices(dock.getCurrentNode());
        QVERIFY2(smoothVerts < 36u, qPrintable(
            QStringLiteral("平滑法线后顶点数 %1 未减少").arg(smoothVerts)));
        stack.undo();
        QCOMPARE(countVertices(dock.getCurrentNode()), 36u);
    }

    // 0°：超过阈值的面保留硬边，角点按面拆分（顶点数比全平滑更多）
    {
        creaseSpin->setValue(0.0);
        const int indexBefore = stack.index();
        normalsBtn->click();
        QVERIFY(stack.index() > indexBefore);
        const unsigned hardVerts = countVertices(dock.getCurrentNode());
        QVERIFY2(hardVerts > smoothVerts, qPrintable(
            QStringLiteral("硬边法线后顶点数 %1 未超过全平滑的 %2")
                .arg(hardVerts).arg(smoothVerts)));
        stack.undo();
    }
}

void FeatureTest::editCommands()
{
    // --- TransformCommand ---
    {
        osg::ref_ptr<osg::MatrixTransform> mt = new osg::MatrixTransform;
        const osg::Matrix newMatrix = osg::Matrix::translate(1.0, 2.0, 3.0);
        TransformCommand cmd(mt.get(), newMatrix);
        cmd.redo();
        QCOMPARE(mt->getMatrix().getTrans(), osg::Vec3d(1.0, 2.0, 3.0));
        cmd.undo();
        QCOMPARE(mt->getMatrix().getTrans(), osg::Vec3d(0.0, 0.0, 0.0));
    }

    // --- VisibilityCommand ---
    {
        osg::ref_ptr<osg::Geode> g = makeCubeGeode(false);
        const unsigned int original = g->getNodeMask();
        VisibilityCommand cmd(g.get(), false);
        cmd.redo();
        QCOMPARE(g->getNodeMask(), 0u);
        cmd.undo();
        QCOMPARE(g->getNodeMask(), original);
    }

    // --- DeleteNodeCommand / DuplicateNodeCommand / WrapNodeCommand ---
    {
        osg::ref_ptr<osg::Group> root = new osg::Group;
        osg::ref_ptr<osg::Geode> child = makeCubeGeode(false);
        root->addChild(child.get());

        DeleteNodeCommand del(root.get(), child.get());
        del.redo();
        QCOMPARE(root->getNumChildren(), 0u);
        del.undo();
        QCOMPARE(root->getNumChildren(), 1u);

        osg::ref_ptr<osg::Node> clone = dynamic_cast<osg::Node*>(child->clone(osg::CopyOp::DEEP_COPY_ALL));
        DuplicateNodeCommand dup(root.get(), clone.get());
        dup.redo();
        QCOMPARE(root->getNumChildren(), 2u);
        QVERIFY(dup.getClone() != nullptr);
        dup.undo();
        QCOMPARE(root->getNumChildren(), 1u);

        WrapNodeCommand wrap(root.get(), child.get());
        wrap.redo();
        QCOMPARE(root->getNumChildren(), 1u);
        QVERIFY(dynamic_cast<osg::MatrixTransform*>(root->getChild(0)) != nullptr);
        QVERIFY(wrap.getWrapper() != nullptr);
        wrap.undo();
        QCOMPARE(root->getChild(0), static_cast<osg::Node*>(child.get()));
    }

    // --- MaterialColorCommand ---
    {
        osg::ref_ptr<osg::Geode> g = makeCubeGeode(false);
        osg::Material* mat = new osg::Material;
        mat->setDiffuse(osg::Material::FRONT_AND_BACK, osg::Vec4(1, 1, 1, 1));
        g->getOrCreateStateSet()->setAttributeAndModes(mat);

        MaterialColorCommand cmd(g.get(), 1, osg::Vec4(1, 1, 1, 1), osg::Vec4(1, 0, 0, 1));
        cmd.redo();
        QCOMPARE(mat->getDiffuse(osg::Material::FRONT_AND_BACK), osg::Vec4(1, 0, 0, 1));
        cmd.undo();
        QCOMPARE(mat->getDiffuse(osg::Material::FRONT_AND_BACK), osg::Vec4(1, 1, 1, 1));
    }

    // --- StateSetCommand ---
    {
        osg::ref_ptr<osg::Geode> g = makeCubeGeode(false);
        osg::ref_ptr<osg::StateSet> oldSS = g->getOrCreateStateSet();
        osg::ref_ptr<osg::Uniform> oldMark = new osg::Uniform("uMark", 1.0f);
        oldSS->addUniform(oldMark.get());

        osg::ref_ptr<osg::StateSet> newSS = new osg::StateSet;
        osg::ref_ptr<osg::Uniform> newMark = new osg::Uniform("uNew", 7.0f);
        newSS->addUniform(newMark.get());

        StateSetCommand cmd(g.get(), oldSS.get(), QStringLiteral("StateSet"));
        cmd.setNewStateSet(newSS.get());

        // applyStateSet 采用深拷贝语义：只能校验“内容”而不是指针本体
        cmd.redo();
        QVERIFY(g->getStateSet() != nullptr);
        QVERIFY(g->getStateSet()->getUniform("uNew") != nullptr);
        QVERIFY(g->getStateSet()->getUniform("uMark") == nullptr);

        cmd.undo();
        QVERIFY(g->getStateSet() != nullptr);
        QVERIFY(g->getStateSet()->getUniform("uMark") != nullptr);
        QVERIFY(g->getStateSet()->getUniform("uNew") == nullptr);
    }

    // --- TextureWrapFilterCommand ---
    {
        osg::ref_ptr<osg::Texture2D> tex = new osg::Texture2D;
        TextureWrapFilterCommand cmd(tex.get(),
            osg::Texture::REPEAT, osg::Texture::REPEAT,
            osg::Texture::LINEAR, osg::Texture::LINEAR,
            osg::Texture::CLAMP, osg::Texture::MIRROR,
            osg::Texture::NEAREST, osg::Texture::NEAREST);
        cmd.redo();
        QCOMPARE(tex->getWrap(osg::Texture::WRAP_S), osg::Texture::CLAMP);
        QCOMPARE(tex->getFilter(osg::Texture::MIN_FILTER), osg::Texture::NEAREST);
        cmd.undo();
        QCOMPARE(tex->getWrap(osg::Texture::WRAP_S), osg::Texture::REPEAT);
        QCOMPARE(tex->getWrap(osg::Texture::WRAP_T), osg::Texture::REPEAT);
    }

    // --- SimplifyCommand：替换 drawable 并可回滚 ---
    {
        osg::ref_ptr<osg::Geode> g = makeCubeGeode(true);
        osg::Drawable* originalDrawable = g->getDrawable(0);

        SimplifyCommand::GeodeSnapshot snap;
        snap.geode = g.get();
        snap.originals.push_back(originalDrawable);
        osg::ref_ptr<osg::Geometry> replacement = new osg::Geometry;
        osg::ref_ptr<osg::Vec3Array> verts = new osg::Vec3Array;
        verts->push_back(osg::Vec3(0, 0, 0));
        verts->push_back(osg::Vec3(1, 0, 0));
        verts->push_back(osg::Vec3(0, 1, 0));
        replacement->setVertexArray(verts.get());
        replacement->addPrimitiveSet(new osg::DrawArrays(GL_TRIANGLES, 0, 3));
        snap.simplified.push_back(replacement.get());

        std::vector<SimplifyCommand::GeodeSnapshot> snapshots;
        snapshots.push_back(std::move(snap));

        SimplifyCommand cmd(std::move(snapshots), QStringLiteral("Test Simplify"));
        cmd.redo();
        QCOMPARE(g->getDrawable(0), static_cast<osg::Drawable*>(replacement.get()));
        cmd.undo();
        QCOMPARE(g->getDrawable(0), originalDrawable);
    }
}

// A4：材质面板的“渲染选项”全链路 —— 预设、混合模式、深度写入、背面剔除、
// 着色模式、多边形模式、线宽、点大小、多边形偏移，每一项都必须真正写入
// StateSet（而不是只在 UI 上变化），且可以整批撤销。
void FeatureTest::nodeEditorMaterialRenderOptions()
{
    QUndoStack stack;
    OSGWidget widget;
    NodeEditorDock dock(&widget, &stack);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(true);
    root->addChild(cube.get());
    widget.setSceneData(root.get());
    dock.setNode(cube.get());

    // 组合框使用 activated 信号（程序化 setCurrentIndex 不会触发）
    auto pick = [](QComboBox* combo, int index) {
        combo->setCurrentIndex(index);
        QMetaObject::invokeMethod(combo, "activated", Qt::DirectConnection,
                                  Q_ARG(int, index));
    };
    auto flush = []() { QTest::qWait(420); }; // 300ms 实时预览提交定时器

    auto* preset = dock.findChild<QComboBox*>(QStringLiteral("comboMaterialPreset"));
    auto* blend = dock.findChild<QComboBox*>(QStringLiteral("comboBlendMode"));
    auto* depthWrite = dock.findChild<QCheckBox*>(QStringLiteral("chkDepthWrite"));
    auto* cull = dock.findChild<QComboBox*>(QStringLiteral("comboCullFace"));
    auto* shade = dock.findChild<QComboBox*>(QStringLiteral("comboShadeModel"));
    auto* polyMode = dock.findChild<QComboBox*>(QStringLiteral("comboPolygonMode"));
    auto* lineWidth = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinLineWidth"));
    auto* pointSize = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinPointSize"));
    auto* polyFactor = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinPolyOffsetFactor"));
    auto* polyUnits = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinPolyOffsetUnits"));
    QVERIFY(preset && blend && depthWrite && cull && shade && polyMode);
    QVERIFY(lineWidth && pointSize && polyFactor && polyUnits);

    // --- 材质预设：Gold ---
    QCOMPARE(stack.count(), 0);
    pick(preset, 1); // 1 = Gold
    flush();
    QCOMPARE(stack.count(), 1);
    // 回归：applyPreset() 末尾的 commitMaterialEdit() 会回调 updateMaterialUI()，
    // 那里曾无条件把预设下拉框重置回 None，表现为“选了条目但文字不变”
    QVERIFY2(preset->currentData().toString() == QStringLiteral("Gold"),
             qPrintable(QStringLiteral("预设下拉框未显示 Gold：text=%1 data='%2'")
                            .arg(preset->currentText(), preset->currentData().toString())));
    {
        osg::StateSet* ss = cube->getStateSet();
        QVERIFY(ss != nullptr);
        auto* mat = dynamic_cast<osg::Material*>(ss->getAttribute(osg::StateAttribute::MATERIAL));
        QVERIFY2(mat != nullptr, "选择 Gold 预设后未生成材质");
        const osg::Vec4 ambient = mat->getAmbient(osg::Material::FRONT);
        // QColor 存储为 8 位/通道，0.33 会被量化到 84/255≈0.3294，容差放至 0.01
        QVERIFY2(std::abs(ambient.r() - 0.33f) < 1e-2f &&
                 std::abs(ambient.g() - 0.22f) < 1e-2f &&
                 std::abs(ambient.b() - 0.03f) < 1e-2f,
                 qPrintable(QStringLiteral("Gold ambient=(%1,%2,%3)")
                                .arg(ambient.r()).arg(ambient.g()).arg(ambient.b())));
        QVERIFY2(std::abs(mat->getShininess(osg::Material::FRONT) - 27.8f) < 1e-2f,
                 "Gold 预设高光指数未生效");
    }
    stack.undo();
    {
        osg::StateSet* ss = cube->getStateSet();
        QVERIFY2(ss == nullptr || ss->getAttribute(osg::StateAttribute::MATERIAL) == nullptr,
                 "撤销预设后材质未移除");
    }
    // 撤销后材质不再命中任何预设，下拉框应自行回到 None（预设名由材质值反推）
    QVERIFY2(preset->currentData().toString().isEmpty(),
             qPrintable(QStringLiteral("撤销后预设下拉框应回到 None：text=%1")
                            .arg(preset->currentText())));

    // --- 混合模式：标准 Alpha ---
    pick(blend, 1);
    flush();
    {
        osg::StateSet* ss = cube->getStateSet();
        QVERIFY(ss != nullptr);
        auto* bf = dynamic_cast<osg::BlendFunc*>(ss->getAttribute(osg::StateAttribute::BLENDFUNC));
        QVERIFY2(bf != nullptr, "混合模式未写入 BlendFunc");
        QCOMPARE(bf->getDestination(), osg::BlendFunc::ONE_MINUS_SRC_ALPHA);
        QCOMPARE(ss->getRenderingHint(), osg::StateSet::TRANSPARENT_BIN);
    }

    // --- 深度写入关闭 ---
    depthWrite->setChecked(false);
    flush();
    {
        auto* depth = dynamic_cast<osg::Depth*>(
            cube->getStateSet()->getAttribute(osg::StateAttribute::DEPTH));
        QVERIFY2(depth != nullptr, "关闭深度写入后未生成 Depth 属性");
        QVERIFY2(!depth->getWriteMask(), "Depth writeMask 仍为 true");
    }

    // --- 背面剔除：Front ---
    pick(cull, 2); // 2 = Front
    flush();
    {
        auto* cf = dynamic_cast<osg::CullFace*>(
            cube->getStateSet()->getAttribute(osg::StateAttribute::CULLFACE));
        QVERIFY2(cf != nullptr, "剔除模式未写入 CullFace");
        QCOMPARE(cf->getMode(), osg::CullFace::FRONT);
    }

    // --- 着色模式：Flat ---
    pick(shade, 1); // 1 = Flat
    flush();
    {
        auto* sm = dynamic_cast<osg::ShadeModel*>(
            cube->getStateSet()->getAttribute(osg::StateAttribute::SHADEMODEL));
        QVERIFY2(sm != nullptr, "着色模式未写入 ShadeModel");
        QCOMPARE(sm->getMode(), (osg::ShadeModel::Mode)GL_FLAT);
    }

    // --- 多边形模式：线框 ---
    pick(polyMode, 1); // 1 = Wireframe (LINE)
    flush();
    {
        auto* pm = dynamic_cast<osg::PolygonMode*>(
            cube->getStateSet()->getAttribute(osg::StateAttribute::POLYGONMODE));
        QVERIFY2(pm != nullptr, "多边形模式未写入 PolygonMode");
        QCOMPARE(pm->getMode(osg::PolygonMode::FRONT_AND_BACK), osg::PolygonMode::LINE);
    }

    // --- 线宽 ---
    lineWidth->setValue(3.0);
    flush();
    {
        auto* lw = dynamic_cast<osg::LineWidth*>(
            cube->getStateSet()->getAttribute(osg::StateAttribute::LINEWIDTH));
        QVERIFY2(lw != nullptr, "线宽未写入 LineWidth");
        QVERIFY2(std::abs(lw->getWidth() - 3.0f) < 1e-3f, "线宽值不正确");
    }

    // --- 点大小 ---
    pointSize->setValue(5.0);
    flush();
    {
        auto* ps = dynamic_cast<osg::Point*>(
            cube->getStateSet()->getAttribute(osg::StateAttribute::POINT));
        QVERIFY2(ps != nullptr, "点大小未写入 Point");
        QVERIFY2(std::abs(ps->getSize() - 5.0f) < 1e-3f, "点大小值不正确");
    }

    // --- 多边形偏移 ---
    polyFactor->setValue(1.5);
    polyUnits->setValue(2.5);
    flush();
    {
        auto* po = dynamic_cast<osg::PolygonOffset*>(
            cube->getStateSet()->getAttribute(osg::StateAttribute::POLYGONOFFSET));
        QVERIFY2(po != nullptr, "多边形偏移未写入 PolygonOffset");
        QVERIFY2(std::abs(po->getFactor() - 1.5f) < 1e-3f &&
                 std::abs(po->getUnits() - 2.5f) < 1e-3f, "多边形偏移值不正确");
    }

    // --- 整批撤销：全部渲染选项与材质都回到初始状态 ---
    while (stack.canUndo()) stack.undo();
    {
        osg::StateSet* ss = cube->getStateSet();
        QVERIFY2(ss == nullptr ||
                 (ss->getAttribute(osg::StateAttribute::MATERIAL) == nullptr &&
                  ss->getAttribute(osg::StateAttribute::BLENDFUNC) == nullptr &&
                  ss->getAttribute(osg::StateAttribute::CULLFACE) == nullptr &&
                  ss->getAttribute(osg::StateAttribute::LINEWIDTH) == nullptr &&
                  ss->getAttribute(osg::StateAttribute::POINT) == nullptr),
                 "批量撤销后仍残留渲染 StateAttribute");
    }

    dock.setNode(nullptr);
    QVERIFY(dock.getCurrentNode() == nullptr);
}

// A5：贴图面板的环绕/过滤模式与“移除贴图”，验证真实改写纹理属性并可撤销。
void FeatureTest::nodeEditorTextureRemoveWrap()
{
    QUndoStack stack;
    OSGWidget widget;
    NodeEditorDock dock(&widget, &stack);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false, true, true);
    osg::ref_ptr<osg::Image> image = new osg::Image;
    image->allocateImage(2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE);
    for (int i = 0; i < 4; ++i)
    {
        unsigned char* px = image->data() + i * 4;
        px[0] = 200; px[1] = static_cast<unsigned char>(i * 50); px[2] = 0; px[3] = 255;
    }
    osg::ref_ptr<osg::Texture2D> tex = new osg::Texture2D(image.get());
    cube->getOrCreateStateSet()->setTextureAttributeAndModes(0, tex.get());
    root->addChild(cube.get());
    widget.setSceneData(root.get());
    dock.setNode(cube.get());

    auto pick = [](QComboBox* combo, int index) {
        combo->setCurrentIndex(index);
        QMetaObject::invokeMethod(combo, "activated", Qt::DirectConnection,
                                  Q_ARG(int, index));
    };

    auto* enabled = dock.findChild<QCheckBox*>(QStringLiteral("chkTextureEnabled"));
    auto* wrapS = dock.findChild<QComboBox*>(QStringLiteral("comboWrapS"));
    auto* wrapT = dock.findChild<QComboBox*>(QStringLiteral("comboWrapT"));
    auto* filter = dock.findChild<QComboBox*>(QStringLiteral("comboFilter"));
    auto* removeBtn = dock.findChild<QPushButton*>(QStringLiteral("btnRemoveTexture"));
    QVERIFY(enabled && wrapS && wrapT && filter && removeBtn);
    QVERIFY2(enabled->isChecked(), "节点带贴图但面板未显示为启用");

    // 默认 Texture2D 的 wrap 是废弃枚举 CLAMP：面板必须显示为
    // Clamp to Edge（index 1），而不是 Mirror Repeat（index 2）——
    // 否则改任何一个环绕/过滤项都会把纹理静默改写成 MIRROR。
    QCOMPARE(tex->getWrap(osg::Texture::WRAP_S), osg::Texture::CLAMP);
    QCOMPARE(wrapS->currentIndex(), 1);
    QCOMPARE(wrapT->currentIndex(), 1);

    // 命令层自检：单独验证 TextureWrapFilterCommand 的 redo/undo 确实改写纹理
    {
        TextureWrapFilterCommand probe(
            tex.get(),
            osg::Texture::REPEAT, osg::Texture::REPEAT,
            osg::Texture::LINEAR, osg::Texture::LINEAR,
            osg::Texture::CLAMP_TO_EDGE, osg::Texture::MIRROR,
            osg::Texture::NEAREST, osg::Texture::NEAREST);
        probe.redo();
        QCOMPARE(tex->getWrap(osg::Texture::WRAP_T), osg::Texture::MIRROR);
        probe.undo();
        QCOMPARE(tex->getWrap(osg::Texture::WRAP_T), osg::Texture::REPEAT);
    }

    // 将纹理恢复为平铺采样（重复）并让面板同步，以便后续断言确定
    tex->setWrap(osg::Texture::WRAP_S, osg::Texture::REPEAT);
    tex->setWrap(osg::Texture::WRAP_T, osg::Texture::REPEAT);
    dock.syncFromNode();
    QCOMPARE(wrapS->currentIndex(), 0);
    QCOMPARE(wrapT->currentIndex(), 0);

    // --- 环绕：Clamp to Edge ---
    pick(wrapS, 1);
    QCOMPARE(tex->getWrap(osg::Texture::WRAP_S), osg::Texture::CLAMP_TO_EDGE);
    QCOMPARE(tex->getWrap(osg::Texture::WRAP_T), osg::Texture::REPEAT);
    pick(wrapT, 2); // Mirror Repeat
    QCOMPARE(tex->getWrap(osg::Texture::WRAP_T), osg::Texture::MIRROR);
    QCOMPARE(stack.count(), 2);
    const int wrapTBeforeUndo = static_cast<int>(tex->getWrap(osg::Texture::WRAP_T));
    stack.undo();
    QVERIFY2(stack.index() == 1 && stack.count() == 2,
             qPrintable(QStringLiteral("undo 后 index=%1 count=%2 undoText=%3 redoText=%4")
                            .arg(stack.index()).arg(stack.count())
                            .arg(stack.undoText()).arg(stack.redoText())));
    QVERIFY2(tex->getWrap(osg::Texture::WRAP_T) == osg::Texture::REPEAT,
             qPrintable(QStringLiteral("撤销后 T=%1（撤销前 %2）")
                            .arg(static_cast<int>(tex->getWrap(osg::Texture::WRAP_T)))
                            .arg(wrapTBeforeUndo)));

    // --- 过滤：Linear ---
    pick(filter, 1);
    QCOMPARE(tex->getFilter(osg::Texture::MIN_FILTER), osg::Texture::LINEAR);
    QCOMPARE(tex->getFilter(osg::Texture::MAG_FILTER), osg::Texture::LINEAR);

    // --- 移除贴图 ---
    const int before = stack.count();
    removeBtn->click();
    QVERIFY2(!enabled->isChecked(), "移除贴图后开关未取消");
    QVERIFY2(cube->getStateSet()->getTextureAttribute(0, osg::StateAttribute::TEXTURE) == nullptr,
             "移除贴图后纹理属性仍存在");
    QVERIFY(stack.count() > before);

    // 撤销恢复贴图
    stack.undo();
    QVERIFY2(cube->getStateSet()->getTextureAttribute(0, osg::StateAttribute::TEXTURE) != nullptr,
             "撤销移除后纹理未恢复");

    dock.setNode(nullptr);
    QVERIFY(dock.getCurrentNode() == nullptr);
}

// 回归：给父节点（通常是模型根 Group）设置贴图必须能覆盖子节点自带的贴图。
// 普通 ON 会被子节点的 Texture2D 遮蔽，表现为“纹理面板里选了图，模型毫无变化”；
// 命令层需用 ON | OVERRIDE 下发，并保证撤销后完全还原。
void FeatureTest::nodeEditorTextureOverridesSubtree()
{
    RenderHarness h;
    QVERIFY(h.ready());
    h.widget.setBackgroundColor(osg::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
    h.widget.setLightEnabled(false);

    // 2x2 纯色贴图（NEAREST 采样，避免混合出中间色）
    auto solidTexture = [](int r, int g, int b) {
        osg::ref_ptr<osg::Image> image = new osg::Image;
        image->allocateImage(2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE);
        for (int i = 0; i < 4; ++i)
        {
            unsigned char* px = image->data() + i * 4;
            px[0] = static_cast<unsigned char>(r);
            px[1] = static_cast<unsigned char>(g);
            px[2] = static_cast<unsigned char>(b);
            px[3] = 255;
        }
        osg::ref_ptr<osg::Texture2D> tex = new osg::Texture2D(image.get());
        tex->setFilter(osg::Texture::MIN_FILTER, osg::Texture::NEAREST);
        tex->setFilter(osg::Texture::MAG_FILTER, osg::Texture::NEAREST);
        return tex;
    };

    // 子节点自带绿色贴图（典型带图模型的结构：贴图挂在几何体/子 Group 上）
    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false, true, true);
    cube->getOrCreateStateSet()->setTextureAttributeAndModes(
        0, solidTexture(0, 200, 0).get(), osg::StateAttribute::ON);
    root->addChild(cube.get());
    h.widget.setSceneData(root.get());
    QTest::qWait(250);

    auto centerPixel = [&h]() {
        h.widget.repaint();
        QTest::qWait(80);
        const QImage img = h.widget.grabFramebuffer();
        return img.isNull() ? QRgb(0) : img.pixel(img.width() / 2, img.height() / 2);
    };

    const QRgb before = centerPixel();
    QVERIFY2(qGreen(before) > qRed(before) + 20,
             qPrintable(QStringLiteral("初始应显示子节点自带的绿色贴图：center=(%1,%2,%3)")
                            .arg(qRed(before)).arg(qGreen(before)).arg(qBlue(before))));

    QUndoStack stack;
    NodeEditorDock dock(&h.widget, &stack);
    dock.setNode(root.get());

    // 在根节点上换红色贴图：必须“压住”子节点的绿色贴图
    osg::ref_ptr<osg::Texture2D> redTex = solidTexture(200, 0, 0);
    stack.push(new TextureCommand(root.get(), nullptr, redTex.get()));
    QVERIFY(root->getStateSet() != nullptr);
    const osg::StateAttribute::GLModeValue mode =
        root->getStateSet()->getTextureMode(0, GL_TEXTURE_2D);
    QVERIFY2((mode & osg::StateAttribute::ON) && (mode & osg::StateAttribute::OVERRIDE),
             "贴上贴图时 unit-0 纹理开关未带 ON|OVERRIDE，子节点贴图会遮蔽父级设置");

    QTest::qWait(250);
    const QRgb after = centerPixel();
    QVERIFY2(qRed(after) > qGreen(after) + 20,
             qPrintable(QStringLiteral("父节点换贴图后模型未变化：center=(%1,%2,%3)")
                            .arg(qRed(after)).arg(qGreen(after)).arg(qBlue(after))));

    // 撤销：根节点贴图与开关都必须清掉，中心像素回到子节点的绿色
    stack.undo();
    QVERIFY2(root->getStateSet()->getTextureAttribute(0, osg::StateAttribute::TEXTURE) == nullptr,
             "撤销后根节点贴图属性仍存在");
    QCOMPARE(static_cast<int>(root->getStateSet()->getTextureMode(0, GL_TEXTURE_2D)),
             static_cast<int>(osg::StateAttribute::INHERIT));
    QTest::qWait(250);
    const QRgb undone = centerPixel();
    QVERIFY2(qGreen(undone) > qRed(undone) + 20,
             qPrintable(QStringLiteral("撤销后未恢复子节点原贴图：center=(%1,%2,%3)")
                            .arg(qRed(undone)).arg(qGreen(undone)).arg(qBlue(undone))));

    dock.setNode(nullptr);
}

// 回归：场景树表头必须横向铺满 Dock（名称列 Stretch + 类型列固定 96）。
// 曾经的缺陷：updateTree()/clearTree() 用 QStandardItemModel::clear() 删掉列，
// 列数从 0 恢复为 2 时 QHeaderView 重建分区表，把逐列的 Stretch/Fixed 重置为
// Interactive，两列都回落到默认 100px，右侧留出大片空白。
void FeatureTest::sceneTreeHeaderFillsWidth()
{
    QMainWindow win;
    auto* dock = new SceneTreeDock(&win);
    win.addDockWidget(Qt::LeftDockWidgetArea, dock);
    win.resize(640, 480);
    win.show();
    QVERIFY(QTest::qWaitForWindowExposed(&win, 5000));

    osg::ref_ptr<osg::Group> root = new osg::Group;
    root->setName("root");
    root->addChild(makeCubeGeode(false));

    auto* view = dock->findChild<QTreeView*>();
    QVERIFY(view != nullptr);
    QHeaderView* h = view->header();

    auto verifyLayout = [&](const char* stage) {
        const int diff = std::abs(h->length() - view->viewport()->width());
        QVERIFY2(diff <= 1,
                 qPrintable(QStringLiteral("%1：表头未能铺满 viewport（headerLength=%2 viewportWidth=%3）")
                                .arg(QString::fromUtf8(stage))
                                .arg(h->length()).arg(view->viewport()->width())));
        QVERIFY2(h->sectionResizeMode(0) == QHeaderView::Stretch,
                 qPrintable(QStringLiteral("%1：名称列不是 Stretch（mode=%2）")
                                .arg(QString::fromUtf8(stage)).arg(int(h->sectionResizeMode(0)))));
        QVERIFY2(h->sectionResizeMode(1) == QHeaderView::Fixed,
                 qPrintable(QStringLiteral("%1：类型列不是 Fixed（mode=%2）")
                                .arg(QString::fromUtf8(stage)).arg(int(h->sectionResizeMode(1)))));
        QVERIFY2(h->sectionSize(1) == 96,
                 qPrintable(QStringLiteral("%1：类型列宽度=%2（期望 96）")
                                .arg(QString::fromUtf8(stage)).arg(h->sectionSize(1))));
    };

    dock->updateTree(root.get());
    QTest::qWait(120);
    verifyLayout("首次加载");

    // 清空后重新载入（以及切换语言）都会重建模型，列宽布局必须仍然生效
    dock->clearTree();
    QTest::qWait(60);
    dock->updateTree(root.get());
    QTest::qWait(120);
    verifyLayout("重建后");

    // Dock 变窄后 Stretch 列跟随视口收缩，仍不出现空白
    win.resize(420, 480);
    QTest::qWait(150);
    verifyLayout("变窄后");

    dock->setParent(nullptr);
    delete dock;
}

// A6：变换等比缩放/重置，以及场景页的光照与背景控制是否接线到渲染控件。
void FeatureTest::nodeEditorTransformAndSceneControls()
{
    QUndoStack stack;
    OSGWidget widget;
    NodeEditorDock dock(&widget, &stack);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::MatrixTransform> mt =
        new osg::MatrixTransform(osg::Matrix::translate(2.0, 0.0, 0.0));
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(true);
    mt->addChild(cube.get());
    root->addChild(mt.get());
    widget.setSceneData(root.get());
    dock.setNode(cube.get()); // 父节点是唯一子节点的变换 → 编辑目标为 mt

    auto* uniform = dock.findChild<QCheckBox*>(QStringLiteral("chkUniformScale"));
    auto* resetBtn = dock.findChild<QPushButton*>(QStringLiteral("btnResetTransform"));
    auto* scaleX = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinScaleX"));
    auto* scaleY = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinScaleY"));
    auto* scaleZ = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinScaleZ"));
    QVERIFY(uniform && resetBtn && scaleX && scaleY && scaleZ);

    // --- 等比缩放：改一轴其余两轴同步 ---
    uniform->setChecked(true);
    scaleX->setValue(2.0);
    QVERIFY2(std::abs(scaleY->value() - 2.0) < 1e-6 && std::abs(scaleZ->value() - 2.0) < 1e-6,
             "等比缩放未同步 Y/Z 轴");
    QTest::qWait(420); // 等待实时预览提交
    QVERIFY2(std::abs(mt->getMatrix().getScale().x() - 2.0) < 1e-4,
             "等比缩放未写入变换矩阵");

    // --- 重置变换 ---
    const int before = stack.count();
    resetBtn->click();
    QVERIFY2(mt->getMatrix().isIdentity(), "重置变换后矩阵非单位矩阵");
    QCOMPARE(stack.count(), before + 1);

    // 撤销恢复缩放
    stack.undo();
    QVERIFY2(std::abs(mt->getMatrix().getScale().x() - 2.0) < 1e-4,
             "撤销重置后缩放未恢复");

    // --- 场景页：光照开关/双面光照/光源位置/背景色 ---
    auto* lightChk = dock.findChild<QCheckBox*>(QStringLiteral("chkLightEnabled"));
    auto* twoSided = dock.findChild<QCheckBox*>(QStringLiteral("chkTwoSided"));
    auto* lightPosX = dock.findChild<QDoubleSpinBox*>(QStringLiteral("spinLightPosX"));
    auto* bgBtn = dock.findChild<QPushButton*>(QStringLiteral("btnBackgroundColor"));
    auto* ambientBtn = dock.findChild<QPushButton*>(QStringLiteral("btnLightAmbient"));
    QVERIFY(lightChk && twoSided && lightPosX && bgBtn && ambientBtn);

    QVERIFY(lightChk->isChecked());
    QVERIFY(widget.isLightEnabled());
    lightChk->setChecked(false);
    QVERIFY2(!widget.isLightEnabled(), "关闭光照后渲染控件仍处于光照开启状态");
    lightChk->setChecked(true);
    QVERIFY(widget.isLightEnabled());

    twoSided->setChecked(false);
    twoSided->setChecked(true);
    lightPosX->setValue(3.0); // 不崩溃即接线正常

    // 背景色 API 往返（颜色按钮会弹模态对话框，此处直接验证底层接口）
    widget.setBackgroundColor(osg::Vec4(0.1f, 0.2f, 0.3f, 1.0f));
    const osg::Vec4 bg = widget.backgroundColor();
    QVERIFY2(std::abs(bg.z() - 0.3f) < 1e-3f, "背景色未写入渲染控件");

    dock.setNode(nullptr);
    QVERIFY(dock.getCurrentNode() == nullptr);
}

// 3D 视图拾取：光标世界坐标与点击选中必须与渲染内容一致。
// 面板的编辑目标完全依赖这条链路（点击模型 -> nodeClicked -> setNode），
// 一旦反投影坐标错位，用户会看到“面板永远提示未选中节点”。
void FeatureTest::viewerPickAndHover()
{
    RenderHarness h;
    QVERIFY(h.ready());

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(true);
    root->addChild(cube.get());
    h.widget.setSceneData(root.get());
    h.widget.fitToView();
    QTest::qWait(300);

    osg::Node* clicked = nullptr;
    int nullClicks = 0;
    QObject::connect(&h.widget, &OSGWidget::nodeClicked, this,
                     [&](osg::Node* n) {
                         if (n) clicked = n;
                         else ++nullClicks;
                     });

    int validHover = 0;
    QObject::connect(&h.widget, &OSGWidget::cursorWorldPosition, this,
                     [&](const osg::Vec3&, bool valid) {
                         if (valid) ++validHover;
                     });

    const QPoint center(h.widget.width() / 2, h.widget.height() / 2);
    for (int i = 0; i < 10 && validHover == 0; ++i)
    {
        sendMouseMove(&h.widget, center);
        QTest::qWait(80);
    }
    QVERIFY2(validHover > 0, "悬停在模型正中未上报有效世界坐标");

    sendMouseClick(&h.widget, center);
    QTest::qWait(300);
    QVERIFY2(clicked != nullptr,
             qPrintable(QStringLiteral("点击模型未选中节点（空点击 %1 次）").arg(nullClicks)));
}

// 回归：真实主窗口内切换“启用材质”不得引发栈溢出。
// 面板单独放在测试里正常，但接到 MainWindow 的撤销/场景树回路后
// 切换材质会直接崩溃（0xC00000FD），此用例覆盖这条真实链路。
void FeatureTest::materialToggleInMainWindow()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* widget = w.findChild<OSGWidget*>();
    auto* dock = w.findChild<NodeEditorDock*>();
    QVERIFY(widget && dock);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(true, true, true);
    root->addChild(cube.get());
    widget->setSceneData(root.get());
    dock->setNode(cube.get());

    auto* chk = dock->findChild<QCheckBox*>(QStringLiteral("chkMaterialEnabled"));
    QVERIFY(chk);

    chk->setChecked(true);
    QTest::qWait(600);
    osg::StateSet* ss = cube->getStateSet();
    QVERIFY2(ss != nullptr, "启用材质后节点仍无 StateSet");
    QVERIFY2(ss->getAttribute(osg::StateAttribute::MATERIAL) != nullptr,
             "启用材质后 StateSet 中没有 Material");

    chk->setChecked(false);
    QTest::qWait(600);
    QVERIFY2(cube->getStateSet() == nullptr ||
                 cube->getStateSet()->getAttribute(osg::StateAttribute::MATERIAL) == nullptr,
             "关闭材质后 Material 仍存在");

    dock->setNode(nullptr);
    QSettings::setDefaultFormat(savedFormat);
}

// 回归：场景树已选中节点后再切换“启用材质”。
// 提交材质编辑会 push 撤销命令 -> MainWindow 刷新场景树 -> 恢复选中触发
// currentChanged -> 再次 setNode() -> flushPendingEdits() 重入提交；
// 当快照与当前状态不相等（例如节点原本没有 StateSet）时每次重入都会
// 再 push 一条命令，形成直到栈溢出的无限递归。
void FeatureTest::materialToggleAfterTreeSelection()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* widget = w.findChild<OSGWidget*>();
    auto* dock = w.findChild<NodeEditorDock*>();
    auto* treeDock = w.findChild<SceneTreeDock*>();
    auto* stack = w.findChild<QUndoStack*>();
    QVERIFY(widget && dock && treeDock && stack);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(true); // 无 StateSet，模拟真实导入模型
    root->addChild(cube.get());
    widget->setSceneData(root.get());

    // 走真实链路：场景树选中 -> nodeSelected -> 编辑器 setNode
    treeDock->updateTree(root.get());
    treeDock->selectNode(cube.get());
    QCOMPARE(dock->getCurrentNode(), cube.get());

    auto* chk = dock->findChild<QCheckBox*>(QStringLiteral("chkMaterialEnabled"));
    QVERIFY(chk);

    chk->setChecked(true);
    QTest::qWait(900); // 等 300ms 实时预览防抖提交
    QVERIFY2(stack->count() == 1,
             qPrintable(QStringLiteral("启用材质应只产生 1 条撤销记录，实际 %1")
                            .arg(stack->count())));
    QVERIFY(cube->getStateSet() != nullptr);
    QVERIFY(cube->getStateSet()->getAttribute(osg::StateAttribute::MATERIAL) != nullptr);

    chk->setChecked(false);
    QTest::qWait(900);
    QVERIFY2(stack->count() == 2,
             qPrintable(QStringLiteral("关闭材质应再产生 1 条撤销记录，实际 %1")
                            .arg(stack->count())));

    dock->setNode(nullptr);
    QSettings::setDefaultFormat(savedFormat);
}

// 启动页拖放：欢迎页自己 acceptDrops(true)，若不同时实现拖放事件，Qt 不会
// 把事件冒泡到 MainWindow，拖到启动页会毫无反应。同时验证只接受本应用支持的
// 格式，并且图片/模型都按 FormatRegistry 分发到对应页面。
void FeatureTest::welcomePageDropOpensFile()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* welcome = w.findChild<WelcomeWidget*>();
    auto* stackWidget = w.findChild<QStackedWidget*>();
    QVERIFY(welcome && stackWidget);
    QCOMPARE(stackWidget->currentIndex(), int(MainWindow::PageWelcome));

    // 拖拽进行中的“松开即可打开”遮罩默认隐藏
    auto* overlay = welcome->findChild<QFrame*>(QStringLiteral("dropOverlay"));
    QVERIFY(overlay);
    QVERIFY(!overlay->isVisible());

    const QDir tmpDir(settingsDir.path());

    // 1) 不支持的格式：拒绝拖放，且松手也不能切页
    const QString txtPath = tmpDir.filePath(QStringLiteral("note.txt"));
    {
        QFile f(txtPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not a model");
    }
    {
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(txtPath)});
        QDragEnterEvent enter(QPoint(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(welcome, &enter);
        QVERIFY2(!enter.isAccepted(), "不支持的扩展名不应接受拖放");

        QDropEvent drop(QPointF(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(welcome, &drop);
    }
    QCOMPARE(stackWidget->currentIndex(), int(MainWindow::PageWelcome));

    // 2) 支持的图片：拖到欢迎页松手 -> 直接切到图片页
    QImage image(16, 16, QImage::Format_RGB32);
    image.fill(Qt::red);
    const QString pngPath = tmpDir.filePath(QStringLiteral("dropped.png"));
    QVERIFY(image.save(pngPath));
    {
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(pngPath)});
        QDragEnterEvent enter(QPoint(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(welcome, &enter);
        QVERIFY2(enter.isAccepted(), "受支持格式应接受拖放");
        QVERIFY2(overlay->isVisible(), "拖入受支持文件时应显示松开提示");

        QDropEvent drop(QPointF(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(welcome, &drop);
    }
    QTRY_COMPARE(stackWidget->currentIndex(), int(MainWindow::PageImage));
    QVERIFY(!overlay->isVisible());
    QVERIFY(w.windowTitle().contains(QStringLiteral("dropped.png")));

    // 3) 支持的模型：拖到主窗口本体（非欢迎页）同样能打开
    {
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(m_cubeFile)});
        QDragEnterEvent enter(QPoint(40, 40), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&w, &enter);
        QVERIFY2(enter.isAccepted(), "模型文件应接受拖放");

        QDropEvent drop(QPointF(40, 40), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&w, &drop);
    }
    QTRY_COMPARE_WITH_TIMEOUT(stackWidget->currentIndex(), int(MainWindow::PageModel), 15000);

    QSettings::setDefaultFormat(savedFormat);
}

void FeatureTest::exportSceneRoundTrip()
{
    // 模拟“导出当前场景”：取场景根节点写盘，再回读校验拓扑规模一致
    osg::ref_ptr<osg::Group> root = new osg::Group;
    root->addChild(makeCubeGeode(false));

    const QString target = QDir(m_tmp.path()).filePath(QStringLiteral("exported.osgb"));
    QVERIFY(osgDB::writeNodeFile(*root, target.toStdString()));
    QVERIFY(QFileInfo(target).size() > 0);

    ModelLoader loader;
    const ModelLoadResult reloaded = loader.loadResult(target);
    QVERIFY2(reloaded.error.isEmpty(), qPrintable(reloaded.error));
    QVERIFY(reloaded.node.valid());
    QCOMPARE(countTriangles(reloaded.node.get()), 12u);
    QCOMPARE(reloaded.info.vertexCount, 24);
}

void FeatureTest::themesAndTranslations()
{
    const QStringList themes = {
        QStringLiteral(":/style/dark.qss"),
        QStringLiteral(":/style/light.qss"),
        QStringLiteral(":/style/nord.qss"),
        QStringLiteral(":/style/solarized.qss")
    };

    QStringList contents;
    for (const QString& path : themes)
    {
        QFile file(path);
        QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(
            QStringLiteral("主题样式缺失: %1").arg(path)));
        const QString css = QString::fromUtf8(file.readAll());
        QVERIFY2(css.size() > 500, qPrintable(
            QStringLiteral("主题样式内容过短: %1").arg(path)));
        contents << css;
    }
    for (int i = 0; i < contents.size(); ++i)
        for (int j = i + 1; j < contents.size(); ++j)
            QVERIFY2(contents[i] != contents[j], "存在重复的主题样式");

    // 应用样式不应崩溃
    for (const QString& css : contents)
        qApp->setStyleSheet(css);
    qApp->setStyleSheet(QString());

    // 翻译资源存在且语言切换生效
    QVERIFY(QFile::exists(QStringLiteral(":/translations/ModelViewer_zh_CN.qm")));
    QVERIFY(QFile::exists(QStringLiteral(":/translations/ModelViewer_en.qm")));

    I18nManager& i18n = I18nManager::instance();
    i18n.setLanguage(I18nManager::Chinese);
    QCOMPARE(i18n.currentLanguage(), I18nManager::Chinese);
    i18n.setLanguage(I18nManager::English);
    QCOMPARE(i18n.currentLanguage(), I18nManager::English);
    i18n.setLanguage(I18nManager::Chinese);
    QCOMPARE(i18n.currentLanguage(), I18nManager::Chinese);
}

// 回归：Dock 布局的保存/恢复。
// 早期版本给 Dock 没设 objectName，saveState 把 6 个 Dock 全存到同一个空
// 键上，restoreState 后启动时布局激活会访问已释放控件（0xC0000005，栈在
// QObject::blockSignals）。这里验证：Dock 均具备唯一名字、保存后重建
// 窗口并恢复布局能正常显示。
void FeatureTest::mainWindowDockLayoutRestore()
{
    // 隔离 QSettings：改用临时 INI 目录，不能读写用户真实注册表配置
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    const int requiredDockCount = 6;
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

        const QList<QDockWidget*> docks = w.findChildren<QDockWidget*>();
        QVERIFY2(docks.size() >= requiredDockCount, qPrintable(
            QStringLiteral("Dock 数量异常: %1").arg(docks.size())));

        QSet<QString> names;
        for (QDockWidget* dock : docks)
        {
            QVERIFY2(!dock->objectName().isEmpty(),
                     "存在未命名的 Dock，saveState/restoreState 会互相覆盖");
            QVERIFY2(!names.contains(dock->objectName()), qPrintable(
                QStringLiteral("Dock 名字重复: %1").arg(dock->objectName())));
            names.insert(dock->objectName());
        }

        // 走产品逻辑保存布局
        SettingsService::saveWindow(&w);
    }

    {
        // 重建窗口：setupUI 内部会自动 restoreWindow，此前的缺陷在
        // show() 阶段必崩，这里同时验证不崩与 Dock 仍在
        MainWindow w2;
        w2.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w2, 5000));
        QVERIFY(w2.findChildren<QDockWidget*>().size() >= requiredDockCount);
    }

    QSettings::setDefaultFormat(savedFormat);
}

// 回归：切换语言后菜单、Dock 标题、页签与表头必须同步重译。
// 早期版本 MainWindow::changeEvent 只重译了部分菜单（漏了“编辑”与“OSG
// 处理器”子菜单），SceneTreeDock / ModelInfoDock / NodeEditorDock 也没有
// 响应 LanguageChange，导致切换后标题与内容仍是旧语言。
void FeatureTest::languageSwitchRetranslatesUi()
{
    QVERIFY(QFile::exists(QStringLiteral(":/translations/ModelViewer_zh_CN.qm")));
    QVERIFY(QFile::exists(QStringLiteral(":/translations/ModelViewer_en.qm")));

    // 隔离 QSettings，避免读到用户真实的窗口布局/最近文件
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto hasMenu = [&w](const QString& needle) {
        const QList<QMenu*> menus = w.findChildren<QMenu*>();
        for (QMenu* menu : menus)
            if (menu->title().contains(needle)) return true;
        return false;
    };
    auto hasAction = [&w](const QString& needle) {
        const QList<QAction*> actions = w.findChildren<QAction*>();
        for (QAction* action : actions)
            if (action->text().contains(needle)) return true;
        return false;
    };
    auto menuByTitle = [&w](const QString& title) -> QMenu* {
        const QList<QMenu*> menus = w.findChildren<QMenu*>();
        for (QMenu* menu : menus)
            if (menu->title() == title) return menu;
        return nullptr;
    };

    QDockWidget* sceneDock = w.findChild<QDockWidget*>(QStringLiteral("sceneTreeDock"));
    QDockWidget* infoDock  = w.findChild<QDockWidget*>(QStringLiteral("modelInfoDock"));
    QDockWidget* nodeDock  = w.findChild<QDockWidget*>(QStringLiteral("nodeEditorDock"));
    QVERIFY(sceneDock && infoDock && nodeDock);

    // 语言切换会重建页签，每次重新查找控件
    auto firstTabText = [nodeDock]() {
        QTabWidget* tabs = nodeDock->findChild<QTabWidget*>();
        return tabs ? tabs->tabText(0) : QString();
    };
    auto settle = []() {
        for (int i = 0; i < 3; ++i) QCoreApplication::processEvents();
    };

    // ---------------- 英文 ----------------
    I18nManager::instance().setLanguage(I18nManager::English);
    settle();
    QVERIFY2(hasMenu(QStringLiteral("Edit")), "切换英文后 Edit 菜单未重译");
    QVERIFY2(hasMenu(QStringLiteral("Handlers")), "切换英文后 OSG Handlers 子菜单未重译");
    QVERIFY2(hasAction(QStringLiteral("Undo")), "切换英文后撤销动作未重译");
    QVERIFY2(hasMenu(QStringLiteral("Panels")), "切换英文后 Panels 子菜单未重译");
    QVERIFY2(hasAction(QStringLiteral("Fit View")), "切换英文后适应视图动作未重译");
    {
        QMenu* panelsMenu = menuByTitle(QStringLiteral("Panels"));
        QVERIFY(panelsMenu);
        QVERIFY2(panelsMenu->actions().size() >= 6,
                 "View > Panels 未包含全部面板开关");
    }
    QCOMPARE(sceneDock->windowTitle(), QStringLiteral("Scene Tree"));
    QCOMPARE(sceneDock->toggleViewAction()->text(), QStringLiteral("Scene Tree"));
    QCOMPARE(infoDock->windowTitle(), QStringLiteral("Info"));
    QCOMPARE(firstTabText(), QStringLiteral("Transform"));
    {
        QTreeView* sceneView = sceneDock->findChild<QTreeView*>();
        QVERIFY(sceneView);
        QCOMPARE(sceneView->model()->headerData(0, Qt::Horizontal).toString(),
                 QStringLiteral("Node"));
        QTreeWidget* infoTree = infoDock->findChild<QTreeWidget*>();
        QVERIFY(infoTree);
        QCOMPARE(infoTree->headerItem()->text(0), QStringLiteral("Property"));
    }

    // 状态栏统计标签（无模型时的默认值与加载后的尺寸）也要跟随语言
    auto statusBarHas = [&w](const QString& needle) {
        const QList<QLabel*> labels = w.findChildren<QLabel*>();
        for (QLabel* label : labels)
            if (label->text().contains(needle)) return true;
        return false;
    };
    QVERIFY2(statusBarHas(QStringLiteral("Vertices: 0")), "英文状态下状态栏未显示英文统计标签");

    const QString imagePath = QDir(settingsDir.path()).filePath(QStringLiteral("lang_test.png"));
    {
        QImage img(8, 4, QImage::Format_RGB32);
        img.fill(Qt::red);
        QVERIFY(img.save(imagePath));
    }
    w.loadModel(imagePath);
    settle();
    QVERIFY2(statusBarHas(QStringLiteral("Image: 8 x 4")), "加载图片后状态栏未显示英文图像尺寸");

    // ---------------- 中文 ----------------
    I18nManager::instance().setLanguage(I18nManager::Chinese);
    settle();
    QVERIFY2(hasMenu(QString::fromUtf8("编辑")), "切换中文后 Edit 菜单未重译");
    QVERIFY2(hasMenu(QString::fromUtf8("处理器")), "切换中文后 OSG 处理器子菜单未重译");
    QVERIFY2(hasAction(QString::fromUtf8("撤销")), "切换中文后撤销动作未重译");
    QVERIFY2(hasMenu(QString::fromUtf8("面板")), "切换中文后 Panels 子菜单未重译");
    QVERIFY2(hasAction(QString::fromUtf8("适应视图")), "切换中文后适应视图动作未重译");
    QCOMPARE(sceneDock->windowTitle(), QString::fromUtf8("场景树"));
    QCOMPARE(sceneDock->toggleViewAction()->text(), QString::fromUtf8("场景树"));
    QCOMPARE(infoDock->windowTitle(), QString::fromUtf8("属性"));
    QCOMPARE(firstTabText(), QString::fromUtf8("变换"));
    QVERIFY2(statusBarHas(QString::fromUtf8("图像：8 x 4")), "切换中文后状态栏图像尺寸未重译");
    {
        QTreeView* sceneView = sceneDock->findChild<QTreeView*>();
        QVERIFY(sceneView);
        QCOMPARE(sceneView->model()->headerData(0, Qt::Horizontal).toString(),
                 QString::fromUtf8("节点"));
        QTreeWidget* infoTree = infoDock->findChild<QTreeWidget*>();
        QVERIFY(infoTree);
        QCOMPARE(infoTree->headerItem()->text(0), QString::fromUtf8("属性"));
    }

    QSettings::setDefaultFormat(savedFormat);
}

// 回归：主菜单及其各级子菜单中的可点击项必须都带图标。
// 早期版本大量菜单项只有文字没有图标（清除最近、删除/隐藏/复制节点、
// 适应视图、显示模式、相机操纵器、渲染开关、OSG 处理器、语言与主题等），
// 新增菜单项漏配图标时这里会直接报出“哪一级菜单 > 哪一项”。
void FeatureTest::menuItemsHaveIcons()
{
    // 隔离 QSettings，避免读到用户真实的窗口布局/最近文件
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    QStringList missing;
    auto visit = [&missing](auto&& self, QMenu* menu) -> void {
        for (QAction* action : menu->actions())
        {
            if (action->isSeparator() || !action->isEnabled())
                continue;
            if (action->icon().isNull())
                missing << menu->title() + QStringLiteral(" > ") + action->text();
            if (action->menu())
                self(self, action->menu());
        }
    };
    // 顶层菜单栏（文件/编辑/视图…）按惯例不显示图标，只检查其下拉内容
    for (QAction* top : w.menuBar()->actions())
        if (top->menu())
            visit(visit, top->menu());

    QVERIFY2(missing.isEmpty(), qPrintable(
        QStringLiteral("以下菜单项缺少图标:\n") + missing.join(QLatin1Char('\n'))));

    QSettings::setDefaultFormat(savedFormat);
}

// 3D 视图键盘：应用级开关（w/l/t/b/e/1-4/f/</>/Esc/Space）必须真的生效，
// osgViewer 内置 handler 只负责无界面状态的按键（s/S/h/c/m/z/Z/*//）。
// 回归点：Qt->OSG 键码必须靠 text() 保留大小写，否则 'S' 被折叠成 's'，
// StatsHandler 的控制台输出与 RecordCameraPathHandler 的回放永远不可达。
void FeatureTest::viewerKeyboardShortcuts()
{
    RenderHarness h;
    QVERIFY(h.ready());
    QTest::qWait(200);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false);
    root->addChild(cube.get());
    h.widget.setSceneData(root.get());
    h.widget.fitToView();
    QTest::qWait(200);

    // ---- 六个内置 handler 都必须注册在 viewer 上 ----
    osgViewer::StatsHandler* statsHandler = nullptr;
    osgViewer::HelpHandler* helpHandler = nullptr;
    int recordPathCount = 0;
    int lodScaleCount = 0;
    int threadingCount = 0;
    int screenCaptureCount = 0;
    for (const auto& handler : h.widget.getViewer()->getEventHandlers())
    {
        if (auto* p = dynamic_cast<osgViewer::StatsHandler*>(handler.get())) statsHandler = p;
        else if (auto* p = dynamic_cast<osgViewer::HelpHandler*>(handler.get())) helpHandler = p;
        else if (dynamic_cast<osgViewer::RecordCameraPathHandler*>(handler.get())) ++recordPathCount;
        else if (dynamic_cast<osgViewer::LODScaleHandler*>(handler.get())) ++lodScaleCount;
        else if (dynamic_cast<osgViewer::ThreadingHandler*>(handler.get())) ++threadingCount;
        else if (dynamic_cast<osgViewer::ScreenCaptureHandler*>(handler.get())) ++screenCaptureCount;
    }
    QVERIFY2(statsHandler != nullptr, "StatsHandler 未注册");
    QVERIFY2(helpHandler != nullptr, "HelpHandler 未注册");
    QCOMPARE(recordPathCount, 1);
    QCOMPARE(lodScaleCount, 1);
    QCOMPARE(threadingCount, 1);
    QCOMPARE(screenCaptureCount, 1);

    // ---- W：实体 → 线框 → 点 → 实体 ----
    QCOMPARE(h.widget.displayMode(), OSGWidget::Solid);
    sendKey(&h.widget, Qt::Key_W, QStringLiteral("w"));
    QCOMPARE(h.widget.displayMode(), OSGWidget::Wireframe);
    sendKey(&h.widget, Qt::Key_W, QStringLiteral("w"));
    QCOMPARE(h.widget.displayMode(), OSGWidget::Points);
    sendKey(&h.widget, Qt::Key_W, QStringLiteral("w"));
    QCOMPARE(h.widget.displayMode(), OSGWidget::Solid);

    // ---- L：光照开关，且每次切换都发出信号 ----
    QSignalSpy lightSpy(&h.widget, &OSGWidget::lightEnabledChanged);
    sendKey(&h.widget, Qt::Key_L, QStringLiteral("l"));
    QVERIFY(!h.widget.isLightEnabled());
    sendKey(&h.widget, Qt::Key_L, QStringLiteral("l"));
    QVERIFY(h.widget.isLightEnabled());
    QCOMPARE(lightSpy.count(), 2);

    // ---- T：关闭纹理 → 内容根写入 GL_TEXTURE_2D=OFF 的覆盖 ----
    sendKey(&h.widget, Qt::Key_T, QStringLiteral("t"));
    QVERIFY(!h.widget.isTextureEnabled());
    {
        osg::StateSet* ss = h.widget.getSceneData()->getStateSet();
        QVERIFY2(ss != nullptr, "关闭纹理后内容根没有 StateSet");
        int offUnits = 0;
        for (const auto& unitModes : ss->getTextureModeList())
            for (const auto& entry : unitModes)
                if (entry.first == GL_TEXTURE_2D && !(entry.second & osg::StateAttribute::ON))
                    ++offUnits;
        QVERIFY2(offUnits > 0, "关闭纹理后未在内容根写入 GL_TEXTURE_2D=OFF");
    }
    sendKey(&h.widget, Qt::Key_T, QStringLiteral("t"));
    QVERIFY(h.widget.isTextureEnabled());

    // ---- B：关闭背面绘制 = 开启背面剔除 ----
    sendKey(&h.widget, Qt::Key_B, QStringLiteral("b"));
    QVERIFY(!h.widget.isBackfaceDrawingEnabled());
    {
        osg::StateSet* ss = h.widget.getSceneData()->getStateSet();
        QVERIFY2(ss != nullptr, "关闭背面绘制后内容根没有 StateSet");
        QVERIFY2((ss->getMode(GL_CULL_FACE) & osg::StateAttribute::ON) != 0,
                 "关闭背面绘制后 GL_CULL_FACE 未开启");
        auto* cf = dynamic_cast<osg::CullFace*>(ss->getAttribute(osg::StateAttribute::CULLFACE));
        QVERIFY2(cf != nullptr, "背面剔除没有 CullFace 属性");
        QCOMPARE(cf->getMode(), osg::CullFace::BACK);
    }
    sendKey(&h.widget, Qt::Key_B, QStringLiteral("b"));
    QVERIFY(h.widget.isBackfaceDrawingEnabled());
    QVERIFY(!((h.widget.getSceneData()->getStateSet()->getMode(GL_CULL_FACE)
               & osg::StateAttribute::ON) != 0));

    // ---- E：帧缓冲模式，离屏 RTT 相机应随开关建立/拆除 ----
    auto* wrapper = dynamic_cast<osg::Group*>(h.widget.getViewer()->getSceneData());
    QVERIFY(wrapper != nullptr);
    QVERIFY2(findCameraByName(wrapper, "PostProcessRTT") == nullptr,
             "默认不应存在离屏 RTT 相机");
    sendKey(&h.widget, Qt::Key_E, QStringLiteral("e"));
    QVERIFY(h.widget.isOffscreenFramebufferEnabled());
    QVERIFY2(findCameraByName(wrapper, "PostProcessRTT") != nullptr,
             "开启离屏帧缓冲后未建立 RTT 相机");
    sendKey(&h.widget, Qt::Key_E, QStringLiteral("e"));
    QVERIFY(!h.widget.isOffscreenFramebufferEnabled());
    QVERIFY2(findCameraByName(wrapper, "PostProcessRTT") == nullptr,
             "关闭离屏帧缓冲后 RTT 相机未拆除");

    // ---- 1-4：相机操纵器切换 ----
    const struct
    {
        int key;
        char ch;
        OSGWidget::ManipulatorType type;
    } manipulators[] = {
        { Qt::Key_2, '2', OSGWidget::Flight },
        { Qt::Key_3, '3', OSGWidget::Drive },
        { Qt::Key_4, '4', OSGWidget::Terrain },
        { Qt::Key_1, '1', OSGWidget::Trackball },
    };
    QCOMPARE(h.widget.manipulatorType(), OSGWidget::Trackball);
    for (const auto& item : manipulators)
    {
        sendKey(&h.widget, item.key, QString(QChar(item.ch)));
        QCOMPARE(h.widget.manipulatorType(), item.type);
    }

    // ---- Space：Trackball / Drive 下 home 都不崩溃 ----
    for (OSGWidget::ManipulatorType type : { OSGWidget::Trackball, OSGWidget::Drive })
    {
        h.widget.setManipulatorType(type);
        sendKey(&h.widget, Qt::Key_Space, QStringLiteral(" "));
        QTest::qWait(120);
        QVERIFY2(!h.widget.grabFramebuffer().isNull(), "Space 重置视图后无法渲染");
    }
    h.widget.setManipulatorType(OSGWidget::Trackball);

    // ---- Esc / f / < / >：窗口级动作通过信号交回主窗口 ----
    QSignalSpy exitSpy(&h.widget, &OSGWidget::exitRequested);
    QSignalSpy fullScreenSpy(&h.widget, &OSGWidget::fullScreenToggleRequested);
    QSignalSpy sizeSpy(&h.widget, &OSGWidget::windowSizeScaleRequested);
    sendKey(&h.widget, Qt::Key_Escape, QString(QChar(0x1b)));
    QCOMPARE(exitSpy.count(), 1);
    sendKey(&h.widget, Qt::Key_F, QStringLiteral("f"));
    QCOMPARE(fullScreenSpy.count(), 1);
    sendKey(&h.widget, Qt::Key_Greater, QStringLiteral(">"));
    sendKey(&h.widget, Qt::Key_Less, QStringLiteral("<"));
    QCOMPARE(sizeSpy.count(), 2);
    QCOMPARE(sizeSpy.at(0).at(0).toBool(), true);
    QCOMPARE(sizeSpy.at(1).at(0).toBool(), false);

    // ---- h / s：按键必须真正到达 HelpHandler / StatsHandler ----
    // 两者的 HUD 相机在第一次处理按键时创建，可作为“事件已派发”的证据。
    sendKey(&h.widget, Qt::Key_H, QStringLiteral("h"));
    QTest::qWait(200);
    QVERIFY2(helpHandler->getCamera() != nullptr, "h 键未触发 HelpHandler");
    sendKey(&h.widget, Qt::Key_S, QStringLiteral("s"));
    QTest::qWait(200);
    QVERIFY2(statsHandler->getCamera() != nullptr, "s 键未触发 StatsHandler");

    // ---- 其余 handler 按键：LOD / 线程 / 相机路径录制 ----
    // 它们的效果依赖场景内容或文件系统（LODScale 需要 LOD 节点、Z 回放需要
    // 已录制的路径文件），这里只验证按键能派发且不破坏渲染。
    sendKey(&h.widget, Qt::Key_Asterisk, QStringLiteral("*"));
    sendKey(&h.widget, Qt::Key_Slash, QStringLiteral("/"));
    sendKey(&h.widget, Qt::Key_M, QStringLiteral("m"));
    sendKey(&h.widget, Qt::Key_Z, QStringLiteral("z")); // 开始录制
    QTest::qWait(250);
    sendKey(&h.widget, Qt::Key_Z, QStringLiteral("z")); // 结束录制
    QTest::qWait(150);
    QVERIFY2(!h.widget.grabFramebuffer().isNull(), "handler 按键后视图无法渲染");
}

// 主窗口：3D 视图里的键盘操作必须与 View 菜单勾选双向同步，节点编辑器的
// Scene 页签也共用同一份光照开关（菜单/键盘/面板三处不能出现分歧）。
void FeatureTest::mainWindowKeyboardMenuSync()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* widget = w.findChild<OSGWidget*>();
    auto* dock = w.findChild<NodeEditorDock*>();
    QVERIFY(widget && dock);

    auto actionOf = [&w](const char* name) {
        return w.findChild<QAction*>(QLatin1String(name));
    };
    QAction* lighting = actionOf("actLighting");
    QAction* textures = actionOf("actTextures");
    QAction* backface = actionOf("actBackfaceDrawing");
    QAction* offscreen = actionOf("actOffscreenFramebuffer");
    QAction* solid = actionOf("actSolidDisplay");
    QAction* wireframe = actionOf("actWireframeDisplay");
    QAction* points = actionOf("actPointsDisplay");
    QAction* cycle = actionOf("actCycleDisplayMode");
    QAction* trackball = actionOf("actTrackballManipulator");
    QAction* flight = actionOf("actFlightManipulator");
    QAction* terrain = actionOf("actTerrainManipulator");
    QVERIFY(lighting && textures && backface && offscreen);
    QVERIFY(solid && wireframe && points && cycle);
    QVERIFY(trackball && flight && terrain);

    auto* lightChk = dock->findChild<QCheckBox*>(QStringLiteral("chkLightEnabled"));
    QVERIFY(lightChk);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false);
    root->addChild(cube.get());
    widget->setSceneData(root.get());
    QTest::qWait(200);

    // ---- L：键盘关闭光照 → 菜单勾选与 Scene 页签复选框同步取消 ----
    sendKey(widget, Qt::Key_L, QStringLiteral("l"));
    QVERIFY(!widget->isLightEnabled());
    QVERIFY2(!lighting->isChecked(), "键盘关闭光照后菜单勾选未同步");
    QVERIFY2(!lightChk->isChecked(), "键盘关闭光照后 Scene 页签复选框未同步");
    // 菜单点击重新打开 → 渲染控件与页面复选框跟随
    lighting->trigger();
    QVERIFY(lighting->isChecked());
    QVERIFY(widget->isLightEnabled());
    QVERIFY(lightChk->isChecked());

    // ---- T / B / E：键盘与菜单双向切换 ----
    sendKey(widget, Qt::Key_T, QStringLiteral("t"));
    QVERIFY(!widget->isTextureEnabled());
    QVERIFY(!textures->isChecked());
    textures->trigger();
    QVERIFY(widget->isTextureEnabled());
    QVERIFY(textures->isChecked());

    sendKey(widget, Qt::Key_B, QStringLiteral("b"));
    QVERIFY(!widget->isBackfaceDrawingEnabled());
    QVERIFY(!backface->isChecked());
    backface->trigger();
    QVERIFY(widget->isBackfaceDrawingEnabled());
    QVERIFY(backface->isChecked());

    sendKey(widget, Qt::Key_E, QStringLiteral("e"));
    QVERIFY(widget->isOffscreenFramebufferEnabled());
    QVERIFY(offscreen->isChecked());
    offscreen->trigger();
    QVERIFY(!widget->isOffscreenFramebufferEnabled());
    QVERIFY(!offscreen->isChecked());

    // ---- W 键与 Cycle Display Mode 菜单共用循环逻辑 ----
    QCOMPARE(widget->displayMode(), OSGWidget::Solid);
    sendKey(widget, Qt::Key_W, QStringLiteral("w"));
    QCOMPARE(widget->displayMode(), OSGWidget::Wireframe);
    QVERIFY2(wireframe->isChecked(), "W 键切到线框后菜单勾选未同步");
    cycle->trigger(); // 线框 → 点
    QCOMPARE(widget->displayMode(), OSGWidget::Points);
    QVERIFY(points->isChecked());
    cycle->trigger(); // 点 → 实体
    QCOMPARE(widget->displayMode(), OSGWidget::Solid);
    QVERIFY(solid->isChecked());

    // ---- 1-4 键与 Camera Manipulator 菜单共用切换逻辑 ----
    QVERIFY(trackball->isChecked());
    sendKey(widget, Qt::Key_2, QStringLiteral("2"));
    QCOMPARE(widget->manipulatorType(), OSGWidget::Flight);
    QVERIFY2(flight->isChecked(), "2 键切到飞行操纵器后菜单勾选未同步");
    QVERIFY(!trackball->isChecked());
    sendKey(widget, Qt::Key_4, QStringLiteral("4"));
    QCOMPARE(widget->manipulatorType(), OSGWidget::Terrain);
    QVERIFY(terrain->isChecked());
    trackball->trigger();
    QCOMPARE(widget->manipulatorType(), OSGWidget::Trackball);
    QVERIFY(trackball->isChecked());

    QSettings::setDefaultFormat(savedFormat);
}

// ---------------------------------------------------------------------------
// 打开 / 导入数据
//
// 打开 = 替换（可多选）：模型可多个且同时留在场景中，矢量合并为一个数据集，
// 图片/栅格只取第一张。导入 = 追加：模型叠加到当前三维场景（矢量页则
// 追加矢量），图片没有导入语义。
// ---------------------------------------------------------------------------

static bool anyLabelContains(const QWidget& root, const QString& needle)
{
    const QList<QLabel*> labels = root.findChildren<QLabel*>();
    for (QLabel* label : labels)
    {
        if (label->text().contains(needle))
            return true;
    }
    return false;
}

void FeatureTest::openMultipleModels()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    // 第二个模型整体右移：两个模型共存时取景包围盒的跨度才会明显变大
    const QString shifted = QDir(m_tmp.path()).filePath(QStringLiteral("feature_cube_x4.osgb"));
    {
        osg::ref_ptr<osg::Group> root = new osg::Group;
        osg::ref_ptr<osg::MatrixTransform> mt =
            new osg::MatrixTransform(osg::Matrix::translate(4.0, 0.0, 0.0));
        mt->addChild(makeCubeGeode(false));
        root->addChild(mt.get());
        QVERIFY(osgDB::writeNodeFile(*root, shifted.toStdString()));
    }

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* viewer = w.findChild<OSGWidget*>();
    auto* stack  = w.findChild<QStackedWidget*>();
    QVERIFY(viewer && stack);
    QVERIFY(viewer->getSceneData() == nullptr);

    auto sceneWidth = [viewer]() -> double {
        osg::Node* node = viewer->getSceneData();
        if (!node)
            return 0.0;
        osg::ComputeBoundsVisitor bounds;
        bounds.setTraversalMask(~OSGWidget::HIGHLIGHT_NODE_MASK);
        node->accept(bounds);
        const osg::BoundingBox& bb = bounds.getBoundingBox();
        return bb.valid() ? bb.xMax() - bb.xMin() : 0.0;
    };

    w.openFiles(QStringList{ m_cubeFile, shifted });

    // 单个立方体跨度 2；两个叠加后应明显超过 3
    QTRY_VERIFY_WITH_TIMEOUT(sceneWidth() > 3.0, 20000);
    QVERIFY2(stack->currentIndex() == int(MainWindow::PageModel),
             "打开多个模型后未切到模型页");
    // 多模型共存后不再有唯一的用户根，导出回退到内容根
    QVERIFY(viewer->getModelRoot() == nullptr);

    QSettings::setDefaultFormat(savedFormat);
}

void FeatureTest::importModelsAppends()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    const QString shifted = QDir(m_tmp.path()).filePath(QStringLiteral("feature_cube_x4.osgb"));
    {
        osg::ref_ptr<osg::Group> root = new osg::Group;
        osg::ref_ptr<osg::MatrixTransform> mt =
            new osg::MatrixTransform(osg::Matrix::translate(4.0, 0.0, 0.0));
        mt->addChild(makeCubeGeode(false));
        root->addChild(mt.get());
        QVERIFY(osgDB::writeNodeFile(*root, shifted.toStdString()));
    }

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* viewer = w.findChild<OSGWidget*>();
    auto* stack  = w.findChild<QStackedWidget*>();
    QVERIFY(viewer && stack);

    auto childCount = [viewer]() -> int {
        osg::Node* node = viewer->getSceneData();
        auto* group = node ? node->asGroup() : nullptr;
        return group ? static_cast<int>(group->getNumChildren()) : -1;
    };

    w.loadModel(m_cubeFile);
    QTRY_VERIFY_WITH_TIMEOUT(childCount() >= 1, 20000);
    const int before = childCount();

    // 导入：追加而不是替换
    w.importFiles(QStringList{ shifted });
    QTRY_COMPARE_WITH_TIMEOUT(childCount(), before + 1, 20000);
    QCOMPARE(stack->currentIndex(), int(MainWindow::PageModel));

    // 图片没有导入语义：场景与当前页面都不应变化
    QImage img(8, 4, QImage::Format_RGB32);
    img.fill(Qt::blue);
    const QString png = QDir(settingsDir.path()).filePath(QStringLiteral("import_denied.png"));
    QVERIFY(img.save(png));

    w.importFiles(QStringList{ png });
    QTest::qWait(200);
    QCOMPARE(childCount(), before + 1);
    QCOMPARE(stack->currentIndex(), int(MainWindow::PageModel));

    QSettings::setDefaultFormat(savedFormat);
}

void FeatureTest::openMultipleVectorsMerges()
{
    const auto savedLanguage = I18nManager::instance().currentLanguage();

    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    QTemporaryDir dataDir;
    QVERIFY(dataDir.isValid());

    const auto writePoints = [](const QString& path, int offset) -> bool {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
            return false;

        QString json = QStringLiteral("{\"type\":\"FeatureCollection\",\"features\":[");
        for (int i = 0; i < 2; ++i)
        {
            if (i > 0)
                json += QLatin1Char(',');
            json += QStringLiteral("{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\","
                                   "\"coordinates\":[%1,%2]},\"properties\":{\"id\":%3}}")
                        .arg(offset + i).arg(offset + i).arg(i);
        }
        json += QStringLiteral("]}");
        file.write(json.toUtf8());
        return true;
    };

    const QString firstFile  = dataDir.filePath(QStringLiteral("points_a.geojson"));
    const QString secondFile = dataDir.filePath(QStringLiteral("points_b.geojson"));
    QVERIFY(writePoints(firstFile, 0));
    QVERIFY(writePoints(secondFile, 10));

    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

        // MainWindow 构造时会把语言重置为系统语言，必须在窗口创建后再切
        I18nManager::instance().setLanguage(I18nManager::English);

        auto* stack = w.findChild<QStackedWidget*>();
        QVERIFY(stack);

        w.openFiles(QStringList{ firstFile, secondFile });

        // 矢量为异步加载：等待两个文件都读完并合并完成
        QVERIFY(QTest::qWaitFor([&] {
            return stack->currentIndex() == int(MainWindow::PageVector)
                && anyLabelContains(w, QStringLiteral("Features: 4"));
        }, 20000));

        // 两个文件各 2 个点，合并后要素数应为 4
        QStringList labelTexts;
        for (QLabel* label : w.findChildren<QLabel*>())
            labelTexts << label->text();
        QVERIFY2(anyLabelContains(w, QStringLiteral("Features: 4")),
                 qPrintable(QStringLiteral("labels: %1").arg(labelTexts.join(" | "))));
        QVERIFY(w.windowTitle().contains(QStringLiteral("points_a.geojson")));
    }

    QSettings::setDefaultFormat(savedFormat);
    I18nManager::instance().setLanguage(savedLanguage);
}

void FeatureTest::openImagesKeepsFirst()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    const QString firstPath  = QDir(settingsDir.path()).filePath(QStringLiteral("first_10x6.png"));
    const QString secondPath = QDir(settingsDir.path()).filePath(QStringLiteral("second_40x30.png"));
    {
        QImage first(10, 6, QImage::Format_RGB32);
        first.fill(Qt::red);
        QVERIFY(first.save(firstPath));

        QImage second(40, 30, QImage::Format_RGB32);
        second.fill(Qt::blue);
        QVERIFY(second.save(secondPath));
    }

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* viewer = w.findChild<ImageViewerWidget*>();
    auto* stack  = w.findChild<QStackedWidget*>();
    QVERIFY(viewer && stack);

    w.openFiles(QStringList{ firstPath, secondPath });

    // 只打开第一张，后面的直接忽略
    QCOMPARE(stack->currentIndex(), int(MainWindow::PageImage));
    QCOMPARE(viewer->imageWidth(), 10);
    QCOMPARE(viewer->imageHeight(), 6);
    QVERIFY(w.windowTitle().contains(QStringLiteral("first_10x6.png")));

    QSettings::setDefaultFormat(savedFormat);
}

// 按需渲染：静态场景停帧，requestRender / 开关切换要能重新驱动循环
void FeatureTest::onDemandRenderingStopsWhenIdle()
{
    OSGWidget w;
    w.resize(320, 240);
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    osg::ref_ptr<osg::Group> root = new osg::Group;
    root->addChild(makeCubeGeode(true));
    w.setSceneData(root);

    // 静态场景：超过静默阈值后渲染循环应自动停止
    QVERIFY(QTest::qWaitFor([&w] { return !w.isRenderLoopActive(); }, 5000));

    // 请求一帧后重新激活
    w.requestRender();
    QVERIFY(w.isRenderLoopActive());
    QVERIFY(QTest::qWaitFor([&w] { return !w.isRenderLoopActive(); }, 5000));

    // 关闭按需渲染时回到常驻循环
    w.setOnDemandRenderingEnabled(false);
    w.requestRender();
    QTest::qWait(800);
    QVERIFY(w.isRenderLoopActive());

    w.setOnDemandRenderingEnabled(true);
    QVERIFY(QTest::qWaitFor([&w] { return !w.isRenderLoopActive(); }, 5000));
}

// 栅格加载必须异步：openFiles 立即返回，结果回到事件循环后自动切页并显示
void FeatureTest::rasterLoadIsAsync()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    const QString tif = createGeoTiff(m_tmp.path(), QStringLiteral("async_raster.tif"));
    QVERIFY2(!tif.isEmpty(), "failed to create GeoTIFF fixture");

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* viewer = w.findChild<ImageViewerWidget*>();
    auto* stack  = w.findChild<QStackedWidget*>();
    QVERIFY(viewer && stack);

    w.openFiles(QStringList{ tif });
    // 未经过事件循环：结果尚未到达，不能已经切到图片页
    QVERIFY(stack->currentIndex() != int(MainWindow::PageImage));

    QVERIFY(QTest::qWaitFor([&] {
        return stack->currentIndex() == int(MainWindow::PageImage);
    }, 20000));
    QCOMPARE(viewer->imageWidth(), 64);
    QCOMPARE(viewer->imageHeight(), 48);
    QVERIFY(w.windowTitle().contains(QStringLiteral("async_raster.tif")));

    QSettings::setDefaultFormat(savedFormat);
}

// 把 OSG notify 输出到 stderr，便于测试中定位着色器/FBO 失败。
struct StderrNotifyHandler : public osg::NotifyHandler
{
    void notify(osg::NotifySeverity level, const char* msg) override
    {
        std::fprintf(stderr, "OSG[%d] %s", static_cast<int>(level), msg);
    }
};

// OSG / GDAL 的进程级单例在 DLL 卸载阶段存在第三方缺陷，测试结束后直接
// 终止进程（与 tst_pipeline 一致），避免 ctest 误报崩溃。
int main(int argc, char** argv)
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

    FeatureTest tc;
    const int rc = QTest::qExec(&tc, argc, argv);

    osgDB::Registry::instance(true);
    shutdownGdal();

    std::fflush(stdout);
    std::fflush(stderr);

    ::TerminateProcess(::GetCurrentProcess(), static_cast<UINT>(rc));
    return rc;
}

#include "tst_features.moc"
