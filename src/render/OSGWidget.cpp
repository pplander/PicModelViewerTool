#include "render/OSGWidget.h"
#include "render/HighlightBuilder.h"
#include "render/MeasureMath.h"
#include "render/PickService.h"
#include "render/PreProcessManager.h"
#include "render/PostProcessManager.h"

#include <QMouseEvent>
#include <QWheelEvent>
#include <QKeyEvent>
#include <QResizeEvent>
#include <QElapsedTimer>
#include <QDir>
#include <QPainter>
#include <QFontMetricsF>
#include <QPointF>

#include <osg/DisplaySettings>
#include <osg/Geode>
#include <osg/Geometry>
#include <osg/PolygonMode>
#include <osg/PolygonOffset>
#include <osg/CullFace>
#include <osg/Material>
#include <osg/LineWidth>
#include <osg/CopyOp>
#include <osg/Math>
#include <osg/Texture2D>
#include <osgGA/TrackballManipulator>
#include <osgGA/OrbitManipulator>
#include <osgGA/StandardManipulator>
#include <osgGA/FlightManipulator>
#include <osgGA/DriveManipulator>
#include <osgGA/TerrainManipulator>
#include <osgGA/GUIEventAdapter>
#include <osgUtil/Optimizer>
#include <osgUtil/IntersectionVisitor>
#include <osg/ComputeBoundsVisitor>
#include <osg/CullSettings>

namespace {
// 与 PostProcessManager 内部的节点掩码保持一致：后处理相机挂着全屏 quad，
// 求交/拾取时必须排除它，否则 quad 会拦截所有射线。注意不能排除 RTT 相机
// （0x2）——开启滤镜后模型内容被挂到 RTT 相机下，排除它会连模型一起跳过。
constexpr unsigned int kPostFxMask    = 0x4u;

// 保守优化：不使用会改写顶点缓冲 / 图元类型的激进选项。MERGE_GEOMETRY /
// MAKE_FAST_GEOMETRY / INDEX_MESH 会破坏 DataVariance=DYNAMIC 且
// useDisplayList=FALSE 的 Geometry（例如 OpenSceneGraph-Data/glider.osg），
// 导致交互漫游几帧后间歇性崩溃。
void optimizeSceneGraph(osg::Node* node)
{
    if (!node) return;

    const unsigned int safeOptFlags =
        osgUtil::Optimizer::SHARE_DUPLICATE_STATE
        | osgUtil::Optimizer::CHECK_GEOMETRY
        | osgUtil::Optimizer::OPTIMIZE_TEXTURE_SETTINGS
        | osgUtil::Optimizer::REMOVE_REDUNDANT_NODES
        | osgUtil::Optimizer::REMOVE_LOADED_PROXY_NODES
        | osgUtil::Optimizer::COMBINE_ADJACENT_LODS
        | osgUtil::Optimizer::FLATTEN_STATIC_TRANSFORMS;
    try {
        osgUtil::Optimizer optimizer;
        optimizer.optimize(node, safeOptFlags);
    } catch (...) {
        // Optimizer 绝不能把应用带崩；退回到未优化的节点，渲染总是安全的。
    }
}

// Custom clamp callback: forces a very small minimum zNear independent of
// nearFarRatio, so models close to the camera (or camera inside the model)
// are never clipped by the near plane.
struct TightNearClamp : public osg::CullSettings::ClampProjectionMatrixCallback
{
    static constexpr double kMinNear = 1e-3;

    template<typename M>
    static void adjust(M& projection, double& znear, double& zfar)
    {
        if (zfar < znear) std::swap(znear, zfar);
        if (znear < kMinNear) znear = kMinNear;
        if (zfar  < znear * 2.0) zfar = znear * 2.0;
        // rebuild perspective projection (or shifted frustum) preserving x/y planes
        double l, r, b, t, n, f;
        if (projection.getFrustum(l, r, b, t, n, f)) {
            double sx = znear / n;
            projection.makeFrustum(l * sx, r * sx, b * sx, t * sx, znear, zfar);
        } else {
            // ortho: keep as-is, only update near/far
            double oL, oR, oB, oT, oN, oF;
            if (projection.getOrtho(oL, oR, oB, oT, oN, oF)) {
                projection.makeOrtho(oL, oR, oB, oT, znear, zfar);
            }
        }
    }

    bool clampProjectionMatrixImplementation(osg::Matrixf& projection, double& znear, double& zfar) const override
    { adjust(projection, znear, zfar); return true; }
    bool clampProjectionMatrixImplementation(osg::Matrixd& projection, double& znear, double& zfar) const override
    { adjust(projection, znear, zfar); return true; }
};

// Qt 按键 → OSG 键码。
// osgViewer 的 handler 靠大小写区分功能：StatsHandler 用 's' 开关面板、'S'
// 打印统计到控制台，RecordCameraPathHandler 用 'z' 录制、'Z' 回放，因此
// 必须用 event->text() 而不是 event->key()（后者对 's'/'S' 都是 Qt::Key_S）。
// 特殊键的 text() 是控制字符或为空，按 OSG 的 KeySymbol 显式映射。
int osgKeyFromEvent(const QKeyEvent* event)
{
    const QString text = event->text();
    if (text.size() == 1)
    {
        const ushort ch = text.at(0).unicode();
        // 只直接传可打印 ASCII（保留大小写）；控制字符（Esc/Enter/Backspace
        // 等）的取值与 OSG 的 KEY_* 不同，交给下面的 key() 映射。
        if (ch >= 0x20 && ch < 0x7f)
            return static_cast<int>(ch);
    }

    switch (event->key())
    {
    case Qt::Key_Escape:    return osgGA::GUIEventAdapter::KEY_Escape;
    case Qt::Key_Space:     return osgGA::GUIEventAdapter::KEY_Space;
    case Qt::Key_Backspace: return osgGA::GUIEventAdapter::KEY_BackSpace;
    case Qt::Key_Tab:       return osgGA::GUIEventAdapter::KEY_Tab;
    case Qt::Key_Return:
    case Qt::Key_Enter:     return osgGA::GUIEventAdapter::KEY_Return;
    case Qt::Key_Left:      return osgGA::GUIEventAdapter::KEY_Left;
    case Qt::Key_Right:     return osgGA::GUIEventAdapter::KEY_Right;
    case Qt::Key_Up:        return osgGA::GUIEventAdapter::KEY_Up;
    case Qt::Key_Down:      return osgGA::GUIEventAdapter::KEY_Down;
    case Qt::Key_PageUp:    return osgGA::GUIEventAdapter::KEY_Page_Up;
    case Qt::Key_PageDown:  return osgGA::GUIEventAdapter::KEY_Page_Down;
    case Qt::Key_Home:      return osgGA::GUIEventAdapter::KEY_Home;
    case Qt::Key_End:       return osgGA::GUIEventAdapter::KEY_End;
    case Qt::Key_Insert:    return osgGA::GUIEventAdapter::KEY_Insert;
    case Qt::Key_Delete:    return osgGA::GUIEventAdapter::KEY_Delete;
    default: break;
    }

    if (event->key() >= Qt::Key_F1 && event->key() <= Qt::Key_F12)
        return osgGA::GUIEventAdapter::KEY_F1 + (event->key() - Qt::Key_F1);

    return 0;
}
} // namespace

// 测量标注叠加层：透明、不吃鼠标事件的普通 QWidget，画在 QOpenGLWidget
// 之上。之所以不用 osgText，是因为 osgText 依赖外部字体文件（fonts/arial.ttf），
// 便携包没有随附字体，缺字体会直接不出文字。
class MeasureOverlayWidget : public QWidget
{
public:
    explicit MeasureOverlayWidget(OSGWidget* owner)
        : QWidget(owner), m_owner(owner)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        // 透明叠加层必须同时声明“不自绘背景”和“透明背景”：只关背景时，
        // 未绘制的像素直接露出未初始化的 backing store，表现为画面花屏
        setAttribute(Qt::WA_NoSystemBackground);
        setAttribute(Qt::WA_TranslucentBackground);
        setAutoFillBackground(false);
        setFocusPolicy(Qt::NoFocus);
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        if (!m_owner)
            return;
        QPainter painter(this);
        // 先把整块区域擦成全透明，再画标注：叠加层尺寸会随视口变化，
        // 上一次留下的旧像素不能残留
        painter.setCompositionMode(QPainter::CompositionMode_Source);
        painter.fillRect(rect(), Qt::transparent);
        painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
        m_owner->paintMeasurements(painter);
    }

private:
    OSGWidget* m_owner = nullptr;
};

#include <OpenThreads/Thread>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <typeinfo>
#include <vector>

OSGWidget::OSGWidget(QWidget* parent)
    : QOpenGLWidget(parent)
{
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    setMinimumSize(200, 200);

    // Ensure widget expands to fill available space
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    m_preProcessManager = new PreProcessManager();
    m_postProcess = std::make_unique<PostProcessManager>();

    // 剖切面对象先建好：启用时只切系数与 StateSet 引用，不再分配属性对象
    m_clipPlaneA = new osg::ClipPlane(0);
    m_clipPlaneB = new osg::ClipPlane(0);

    initViewer();

    // 测量标注叠加层（按需显示：没有测量结果时隐藏，不遮挡 GL 画面）
    m_measureOverlay = new MeasureOverlayWidget(this);
    syncMeasureOverlay();

    // 渲染循环：活动时 16ms；场景静默一段时间后自动停表，避免静态场景也
    // 常驻满帧重绘（笔记本耗电/风扇/独显常亮的主要原因）。
    connect(&m_timer, &QTimer::timeout, this, QOverload<>::of(&OSGWidget::update));
    m_idleTimer.setSingleShot(true);
    connect(&m_idleTimer, &QTimer::timeout, this, &OSGWidget::onRenderIdle);
    ensureRenderLoop();
}

// ---------------------------------------------------------------------------
// 按需渲染调度
// ---------------------------------------------------------------------------
// 设计：任何会改变画面的入口调用 requestRender()，它先 update() 保证这一帧
// 一定画出来，再把“静默计时器”推后。静默计时器到期时，只要没有需要持续
// 出帧的理由（场景动画 / 前处理后处理特效 / 显式 hold），就把 16ms 定时器
// 停掉；下一次 requestRender() 再把它唤醒。

void OSGWidget::requestRender()
{
    update();
    ensureRenderLoop();
}

void OSGWidget::holdContinuousRendering(int milliseconds)
{
    if (milliseconds <= 0) return;
    const qint64 remain = m_continuousHold.hasExpired() ? 0 : m_continuousHold.remainingTime();
    m_continuousHold.setRemainingTime(std::max<qint64>(0, remain) + milliseconds);
    ensureRenderLoop();
}

void OSGWidget::ensureRenderLoop()
{
    if (!m_timer.isActive())
        m_timer.start(16);

    // 按需渲染被关闭时保持常驻满帧（旧行为）
    if (!m_onDemandRendering)
    {
        m_idleTimer.stop();
        return;
    }

    // 需要连续出帧时不必反复探测；否则安排一次静默检查
    if (needsContinuousFrames())
        m_idleTimer.stop();
    else
        m_idleTimer.start(500);
}

void OSGWidget::setOnDemandRenderingEnabled(bool enabled)
{
    m_onDemandRendering = enabled;
    if (enabled)
    {
        ensureRenderLoop();
        return;
    }

    m_idleTimer.stop();
    if (!m_timer.isActive())
        m_timer.start(16);
    requestRender();
}

void OSGWidget::onRenderIdle()
{
    if (needsContinuousFrames())
    {
        m_idleTimer.start(500);
        return;
    }

    // 场景已静止：停掉定时器。注意这里不调用 update()，最后一帧已经呈现。
    m_timer.stop();
}

bool OSGWidget::needsContinuousFrames() const
{
    // 1) 显式要求（相机路径回放等）
    if (!m_continuousHold.hasExpired() && m_continuousHold.remainingTime() != 0)
        return true;

    // 2) 场景自带逐帧动画（osgAnimation 的骨骼/形变/动画管理器）
    if (m_sceneHasAnimation)
        return true;

    // 3) 前处理/后处理特效：时间 uniform 逐帧推进，停表会冻住动画
    if (m_preProcessManager && m_preProcessManager->hasEnabledEffects())
        return true;
    if (m_postProcess && m_postProcess->hasEnabledEffects())
        return true;

    return false;
}

namespace {
// 识别 osgAnimation 场景：动画管理器以 update callback 形式挂在节点上，
// 骨骼/形变几何则是 drawable。用 typeid 名字判断，避免为这里的探测引入
// osgAnimation 头文件依赖（项目其他部分并不直接使用它）。
class AnimationDetectVisitor : public osg::NodeVisitor
{
public:
    AnimationDetectVisitor()
        : osg::NodeVisitor(osg::NodeVisitor::TRAVERSE_ALL_CHILDREN) {}

    void apply(osg::Node& node) override
    {
        if (found) return;
        if (node.getUpdateCallback() && isAnimationType(*node.getUpdateCallback()))
            found = true;
        traverse(node);
    }

    void apply(osg::Geode& geode) override
    {
        if (found) return;
        if (geode.getUpdateCallback() && isAnimationType(*geode.getUpdateCallback()))
            found = true;
        for (unsigned int i = 0; i < geode.getNumDrawables() && !found; ++i)
        {
            if (isAnimationType(*geode.getDrawable(i)))
                found = true;
        }
        traverse(geode);
    }

    bool found = false;

private:
    static bool isAnimationType(const osg::Object& object)
    {
        const char* name = typeid(object).name();
        return name && std::strstr(name, "osgAnimation") != nullptr;
    }
};
} // namespace

bool OSGWidget::detectSceneAnimation(osg::Node* node)
{
    if (!node) return false;
    AnimationDetectVisitor visitor;
    node->accept(visitor);
    return visitor.found;
}

OSGWidget::~OSGWidget()
{
    m_timer.stop();
    m_idleTimer.stop();

    // 显式拆解视图：Viewer / Camera / 嵌入式窗口互相持有引用，若直接交给
    // 成员析构，osgViewer 会在进程退出阶段才释放，届时观察者集合已失效，
    // osg::ObserverSet::signalObjectDeleted 会因野指针崩溃。
    if (m_viewer.valid())
    {
        m_viewer->setSceneData(nullptr);
        m_viewer->setCameraManipulator(nullptr);
        m_viewer->setDone(true);
        if (m_viewer->getCamera())
            m_viewer->getCamera()->setGraphicsContext(nullptr);
    }

    m_savedRootStateSet = nullptr;
    m_wireframeOverlay  = nullptr;
    m_overlayGroup      = nullptr;
    m_highlightGeode    = nullptr;
    m_selectedNode      = nullptr;
    m_sceneContent      = nullptr;
    m_sceneWrapper      = nullptr;
    m_modelRoot         = nullptr;
    if (m_postProcess)
        m_postProcess->detach(nullptr);
    m_postProcess.reset();
    delete m_preProcessManager;
}

void OSGWidget::initViewer()
{
    m_viewer = new osgViewer::Viewer;

    // osgViewer 默认把 Esc 登记为“结束渲染循环”的按键（ViewerBase::setKeyEventSetsDone
    // 默认就是 KEY_Escape）：一旦 done 标志置位，frame() 直接返回，既不清屏也不再
    // 出帧，而 Qt 仍会把这块 FBO 合成到窗口上，看起来就是残留/未初始化的花屏。
    // 本控件的 Esc 是“退出测量 / 退出全屏”，与渲染循环无关，必须关掉这个默认行为。
    m_viewer->setKeyEventSetsDone(0);

    // Graphics window embedded - use 1x1 initially, will be updated in resizeGL
    osg::ref_ptr<osg::GraphicsContext::Traits> traits = new osg::GraphicsContext::Traits;
    traits->x = 0;
    traits->y = 0;
    traits->width = 1;
    traits->height = 1;
    traits->windowDecoration = false;
    traits->doubleBuffer = true;
    traits->sharedContext = nullptr;
    traits->inheritedWindowData = nullptr;
    traits->samples = 4;  // Match QSurfaceFormat multisampling

    m_graphicsWindow = new osgViewer::GraphicsWindowEmbedded(traits.get());
    m_viewer->getCamera()->setGraphicsContext(m_graphicsWindow.get());
    m_viewer->getCamera()->setViewport(new osg::Viewport(0, 0, 1, 1));

    // QOpenGLWidget 的渲染目标是 Qt 管理的 FBO 而非原生后缓冲，GL_BACK 在
    // 该 FBO 上无效（每帧 INVALID_ENUM 导致渲染被丢弃、交互卡死），必须
    // 显式指定颜色附件 0。
    m_viewer->getCamera()->setDrawBuffer(GL_COLOR_ATTACHMENT0);

    // Default background color
    m_viewer->getCamera()->setClearColor(osg::Vec4(0.2f, 0.2f, 0.25f, 1.0f));

    // Auto near/far: use primitives for tighter bounds, smaller ratio so near plane
    // is closer to camera (avoid clipping when zooming in). Custom clamp callback
    // additionally forces a sub-millimeter minimum zNear regardless of zFar/ratio.
    m_viewer->getCamera()->setComputeNearFarMode(osg::CullSettings::COMPUTE_NEAR_FAR_USING_PRIMITIVES);
    m_viewer->getCamera()->setNearFarRatio(0.00001);
    m_viewer->getCamera()->setClampProjectionMatrixCallback(new TightNearClamp);

    // Set up camera manipulator
    m_viewer->setCameraManipulator(new osgGA::TrackballManipulator);

    // Threading model
    m_viewer->setThreadingModel(osgViewer::Viewer::SingleThreaded);

    // Light
    setupLight();

    // Display state set for wireframe/points modes
    m_displayStateSet = new osg::StateSet;

    // Register OSG built-in event handlers。键位与 osgViewer 示例保持一致：
    //   s 统计面板 / S 统计打印到控制台 / h 帮助 / c 截图 / m 线程模式
    //   * 增大 LOD Scale / '/' 减小 LOD Scale / z 录制相机路径 / Z 回放
    // 'w'/'l'/'t'/'b' 不交给 osgGA::StateSetManipulator：它直接改 StateSet，
    // 会绕过 m_displayMode / m_lightEnabled，导致菜单勾选状态与渲染不一致。
    // 'f'/'<'/'>' 也不交给 osgViewer::WindowSizeHandler：嵌入式 GraphicsWindow
    // 的 setWindowRectangle 是空实现，全屏与窗口缩放统一由主窗口执行。
    m_viewer->addEventHandler(new osgViewer::StatsHandler);
    m_viewer->addEventHandler(new osgViewer::ThreadingHandler);
    m_viewer->addEventHandler(new osgViewer::ScreenCaptureHandler);
    m_viewer->addEventHandler(new osgViewer::HelpHandler);
    m_viewer->addEventHandler(new osgViewer::LODScaleHandler);
    // 录制文件由 osgDB 的 FileUtils 用本地编码打开（临时目录可能含中文用户名），
    // 这里不能传 UTF-8。
    m_viewer->addEventHandler(new osgViewer::RecordCameraPathHandler(
        (QDir::tempPath() + QStringLiteral("/picmodelviewer_camera.path")).toLocal8Bit().toStdString(), 25.0f));
}

void OSGWidget::setupLight()
{
    m_light = new osg::Light;
    m_light->setLightNum(0);
    m_light->setPosition(osg::Vec4(1.0f, 1.0f, 1.0f, 0.0f));
    m_light->setAmbient(osg::Vec4(0.2f, 0.2f, 0.2f, 1.0f));
    m_light->setDiffuse(osg::Vec4(0.8f, 0.8f, 0.8f, 1.0f));
    m_light->setSpecular(osg::Vec4(0.5f, 0.5f, 0.5f, 1.0f));

    m_viewer->setLight(m_light.get());
    m_viewer->getCamera()->setReferenceFrame(osg::Transform::ABSOLUTE_RF);

    // Enable lighting by default
    m_viewer->getCamera()->getOrCreateStateSet()->setMode(GL_LIGHTING,
        osg::StateAttribute::ON);
    m_viewer->getCamera()->getOrCreateStateSet()->setMode(GL_LIGHT0,
        osg::StateAttribute::ON);
}

void OSGWidget::setSceneData(osg::Node* node)
{
    if (!m_viewer) return;

    // Stop rendering timer while replacing scene to avoid race condition
    m_timer.stop();

    // 先拆掉后处理链：把模型内容从 RTT 相机挂回包装层并恢复 cull/node mask，
    // 否则旧内容会被固定在离屏相机下无法替换。
    if (m_postProcess && m_postProcess->isInitialized() && m_sceneWrapper.valid())
        m_postProcess->detach(m_sceneWrapper.get());

    // 前处理绑定里存着旧场景的 StateSet 快照，换场景前先还原并释放引用，
    // 否则旧模型会带着特效着色器，撤销/重新加载回去时材质纹理仍然是错的
    if (m_preProcessManager)
        m_preProcessManager->detach();

    // Clear any existing selection highlight
    clearSelection();

    // 换场景后包围盒、测量结果与剖切状态都失效
    invalidateSceneBounds();
    clearMeasurements();
    m_clipPlaneCurrent = nullptr;

    // Remove overlay group from old scene
    if (m_overlayGroup && m_overlayGroup->getNumParents() > 0)
    {
        m_overlayGroup->getParent(0)->removeChild(m_overlayGroup);
    }

    // Detach wireframe overlay from old scene and clear its children so it
    // does not hold a stale reference to the previous model. The overlay
    // itself is rebuilt lazily on demand inside updateDisplayMode().
    if (m_wireframeOverlay)
    {
        for (unsigned i = m_wireframeOverlay->getNumParents(); i > 0; --i)
            m_wireframeOverlay->getParent(i - 1)->removeChild(m_wireframeOverlay);
        m_wireframeOverlay->removeChildren(0, m_wireframeOverlay->getNumChildren());
    }
    m_modelRoot = nullptr;

    // Re-create overlay group
    m_overlayGroup = new osg::Group;
    m_overlayGroup->setNodeMask(HIGHLIGHT_NODE_MASK);
    m_overlayGroup->setName("_highlight_overlay");

    if (node)
    {
        optimizeSceneGraph(node);

        // Set new scene data BEFORE detaching old root,
        // so the viewer always holds a valid scene graph.
        //
        // 注意：Geode/Billboard 等叶子节点虽然继承 Group，但它们的 children
        // 语义是 Drawable 列表（OSG 3.6 中 Geode::getNumDrawables() 等价于
        // getNumChildren()）。直接向其中 addChild(Group) 会让
        // IntersectionVisitor 把 Group 当作 Drawable 遍历而崩溃，因此叶子
        // 根节点必须外包一层真正的 Group 承载覆盖层。
        osg::Group* root = dynamic_cast<osg::Geode*>(node) ? nullptr : node->asGroup();
        if (!root)
        {
            root = new osg::Group;
            root->setName("_content_root");
            root->addChild(node);
        }
        root->addChild(m_overlayGroup);

        // Remember the user-supplied node; the wireframe overlay (when used)
        // will clone this on demand the first time the user switches to
        // Solid+Wireframe mode, so loading a model does NOT alter the scene
        // graph for the common Solid/Wireframe/Points display modes.
        m_modelRoot = node;
        m_sceneContent = root;
        refreshSceneBounds();

        // 场景包装层：后处理相机需要与模型内容互为兄弟节点，避免把相机
        // 挂到模型根下面导致 polygon mode 等状态污染全屏 quad。
        if (!m_sceneWrapper)
        {
            m_sceneWrapper = new osg::Group;
            m_sceneWrapper->setName("_scene_wrapper");
        }
        m_sceneWrapper->removeChildren(0, m_sceneWrapper->getNumChildren());
        m_sceneWrapper->addChild(root);

        m_viewer->setSceneData(m_sceneWrapper);
        fitToView();
    }
    else
    {
        m_sceneContent = nullptr;
        if (m_sceneWrapper)
            m_sceneWrapper->removeChildren(0, m_sceneWrapper->getNumChildren());
        m_viewer->setSceneData(nullptr);
    }

    updateDisplayMode();

    // 新场景的内容根是新的 StateSet，纹理/背面绘制开关需要重新应用
    applyTextureMode();
    applyBackfaceMode();

    // 场景自带逐帧动画时不能停表（否则骨骼/形变会冻住）
    m_sceneHasAnimation = detectSceneAnimation(m_sceneContent.get());

    // Restart rendering
    requestRender();

    // Re-attach pre-process if any effect is enabled
    if (m_preProcessManager && m_preProcessManager->hasEnabledEffects()) {
        if (auto* root = m_sceneContent.valid() ? m_sceneContent->asGroup() : nullptr) {
            m_preProcessManager->attach(root);
        }
    }

    // 后处理滤镜或离屏帧缓冲开启时，为新场景重建 RTT 链
    if (m_postProcess && (m_postProcess->hasEnabledEffects() || m_offscreenFramebuffer)
        && m_sceneContent.valid())
        ensurePostProcessInitialized();

    emit sceneChanged();
}

osg::Node* OSGWidget::getSceneData() const
{
    return m_sceneContent.get();
}

void OSGWidget::appendSceneData(osg::Node* node)
{
    if (!m_viewer || !node) return;

    // 还没有任何模型时，追加等价于首次打开
    auto* content = m_sceneContent.valid() ? m_sceneContent->asGroup() : nullptr;
    if (!content)
    {
        setSceneData(node);
        return;
    }

    optimizeSceneGraph(node);

    // 追加到内容根，与高亮覆盖层同级。内容根的 StateSet 已经带着当前的
    // 显示模式 / 纹理 / 背面绘制设置，新节点自然继承；RTT 链挂在场景包装
    // 层上、结构不变，无需重建。取景统一由调用方在批次结束后做。
    content->addChild(node);

    // 包围盒变大后取景/剖切范围都要跟着更新
    invalidateSceneBounds();
    refreshSceneBounds();

    // 多模型共存后不再有唯一的“用户根”：导出回退到内容根
    m_modelRoot = nullptr;

    // Solid+Wireframe 的第二遍线框是内容快照，必须重建才能覆盖新模型
    if (m_displayMode == SolidAndWireframe)
    {
        if (m_wireframeOverlay)
        {
            for (unsigned i = m_wireframeOverlay->getNumParents(); i > 0; --i)
                m_wireframeOverlay->getParent(i - 1)->removeChild(m_wireframeOverlay);
            m_wireframeOverlay->removeChildren(0, m_wireframeOverlay->getNumChildren());
            m_wireframeOverlay = nullptr;
        }
        updateDisplayMode();
    }

    // 追加的模型可能带 osgAnimation 内容，需要重新判定是否维持连续出帧
    m_sceneHasAnimation = m_sceneHasAnimation || detectSceneAnimation(node);

    // Restart rendering
    requestRender();
    emit sceneChanged();
}

void OSGWidget::setDisplayMode(DisplayMode mode)
{
    m_displayMode = mode;
    updateDisplayMode();
    requestRender();
    emit displayModeChanged(mode);
}

void OSGWidget::cycleDisplayMode()
{
    // 与 osgGA::StateSetManipulator 的 W 键一致：面 → 线框 → 点 → 面。
    // SolidAndWireframe 是额外模式，从它进入循环时回到实体。
    switch (m_displayMode)
    {
    case Solid:     setDisplayMode(Wireframe); break;
    case Wireframe: setDisplayMode(Points);    break;
    case Points:
    case SolidAndWireframe:
    default:        setDisplayMode(Solid);     break;
    }
}

osg::ref_ptr<osg::Group> OSGWidget::wireframeSource() const
{
    // 单模型：克隆用户根最干净（不含高亮 / 线框覆盖层）。
    // 多模型（m_modelRoot 已被清空）：退化为内容根里除覆盖层以外的子节点。
    osg::ref_ptr<osg::Group> source = new osg::Group;
    if (m_modelRoot.valid())
    {
        source->addChild(m_modelRoot.get());
        return source;
    }

    auto* content = m_sceneContent.valid() ? m_sceneContent->asGroup() : nullptr;
    if (!content)
        return source;

    for (unsigned i = 0; i < content->getNumChildren(); ++i)
    {
        osg::Node* child = content->getChild(i);
        if (child == m_overlayGroup.get() || child == m_wireframeOverlay.get())
            continue;
        source->addChild(child);
    }
    return source;
}

void OSGWidget::updateDisplayMode()
{
    if (!m_viewer || !m_sceneContent.valid()) return;

    // 只在模型内容根上设置绘制模式；场景包装层同时挂着 RTT/后处理相机，
    // 在它身上设置 POLYGONMODE 会把全屏 quad 也变成线框。
    osg::StateSet* rootSS = m_sceneContent->getOrCreateStateSet();

    // Remove previous polygon mode
    rootSS->removeAttribute(osg::StateAttribute::POLYGONMODE);
    rootSS->removeAttribute(osg::StateAttribute::POLYGONOFFSET);
    rootSS->setMode(GL_POLYGON_OFFSET_FILL, osg::StateAttribute::OFF);

    // Wireframe overlay (second pass) is off by default; only enabled when
    // SolidAndWireframe is selected.
    if (m_wireframeOverlay)
        m_wireframeOverlay->setNodeMask(0u);

    // Tear down the lazily-built wireframe overlay whenever we leave the
    // Solid+Wireframe mode, so the scene graph stays exactly as the loader
    // produced it for the standard display modes (no clones, no extra
    // memory, no surprise side effects on picking / bounds / export).
    auto destroyWireframeOverlay = [this]() {
        if (!m_wireframeOverlay) return;
        for (unsigned i = m_wireframeOverlay->getNumParents(); i > 0; --i)
            m_wireframeOverlay->getParent(i - 1)->removeChild(m_wireframeOverlay);
        m_wireframeOverlay->removeChildren(0, m_wireframeOverlay->getNumChildren());
        m_wireframeOverlay = nullptr;
    };

    // 必须带 OVERRIDE：模型节点自带的 PolygonMode（例如材质页曾把绘制模式
    // 写进节点 StateSet）会盖住继承下来的值，用户看到的就是工具栏的实体/
    // 线框/点切换“锁死”在材质里选的那一种。写在这一层的 OVERRIDE 仍然输给
    // 带 OVERRIDE 的后代（下方线框覆盖层正是这样自证 LINE 的）。
    const osg::StateAttribute::GLModeValue forceMode =
        osg::StateAttribute::ON | osg::StateAttribute::OVERRIDE;

    switch (m_displayMode)
    {
    case Solid:
        rootSS->setAttributeAndModes(
            new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK, osg::PolygonMode::FILL),
            forceMode);
        break;
    case Wireframe:
        rootSS->setAttributeAndModes(
            new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK, osg::PolygonMode::LINE),
            forceMode);
        break;
    case Points:
        rootSS->setAttributeAndModes(
            new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK, osg::PolygonMode::POINT),
            forceMode);
        break;
    case SolidAndWireframe:
    {
        // First pass: solid fill, pushed back via polygon offset so that the
        // wireframe pass sits cleanly on top without z-fighting.
        rootSS->setAttributeAndModes(
            new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK, osg::PolygonMode::FILL),
            forceMode);
        // offset 值与开关同样要压住节点级设置：材质页把多边形偏移复位成 0
        // 时会留下 GL_POLYGON_OFFSET_FILL=OFF 和空属性，那样两遍渲染会重叠
        // 打架。
        rootSS->setAttributeAndModes(new osg::PolygonOffset(2.0f, 2.0f), forceMode);
        rootSS->setMode(GL_POLYGON_OFFSET_FILL, forceMode);

        // Second pass: lazily build (the first time we enter this mode) a
        // sibling node that re-renders the same model with PolygonMode=LINE
        // + bright emissive material. This stays attached only while this
        // mode is selected; it is torn down below for any other mode.
        if (!m_wireframeOverlay)
        {
            m_wireframeOverlay = new osg::Group;
            m_wireframeOverlay->setName("_wireframe_overlay");

            auto* wss = m_wireframeOverlay->getOrCreateStateSet();
            wss->setAttributeAndModes(
                new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK,
                                     osg::PolygonMode::LINE),
                osg::StateAttribute::ON | osg::StateAttribute::OVERRIDE);
            wss->setAttributeAndModes(
                new osg::LineWidth(1.5f),
                osg::StateAttribute::ON | osg::StateAttribute::OVERRIDE);
            wss->setMode(GL_LIGHTING,
                osg::StateAttribute::OFF | osg::StateAttribute::OVERRIDE);
            wss->setTextureMode(0, GL_TEXTURE_2D,
                osg::StateAttribute::OFF | osg::StateAttribute::OVERRIDE);

            auto* mat = new osg::Material;
            mat->setColorMode(osg::Material::OFF);
            mat->setEmission(osg::Material::FRONT_AND_BACK,
                             osg::Vec4(1.0f, 0.85f, 0.1f, 1.0f));
            mat->setAmbient(osg::Material::FRONT_AND_BACK,
                            osg::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
            mat->setDiffuse(osg::Material::FRONT_AND_BACK,
                            osg::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
            mat->setSpecular(osg::Material::FRONT_AND_BACK,
                             osg::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
            wss->setAttributeAndModes(mat,
                osg::StateAttribute::ON | osg::StateAttribute::OVERRIDE);

            // Deep-copy node hierarchy only; drawables / state are shared,
            // so we never multi-parent the original model node (which can
            // crash OSG visitors that walk a node's parent chain).
            osg::ref_ptr<osg::Group> source = wireframeSource();
            osg::ref_ptr<osg::Object> objClone =
                source->clone(osg::CopyOp(osg::CopyOp::DEEP_COPY_NODES));
            osg::ref_ptr<osg::Node> wfClone =
                dynamic_cast<osg::Node*>(objClone.get());
            if (wfClone.valid())
                m_wireframeOverlay->addChild(wfClone.get());
        }
        if (m_wireframeOverlay)
        {
            if (auto* sceneRoot = m_sceneContent->asGroup())
            {
                if (m_wireframeOverlay->getNumParents() == 0)
                    sceneRoot->addChild(m_wireframeOverlay);
            }
            m_wireframeOverlay->setNodeMask(HIGHLIGHT_NODE_MASK);
        }
        break;
    }
    }

    if (m_displayMode != SolidAndWireframe)
        destroyWireframeOverlay();
}

void OSGWidget::setBackgroundColor(const osg::Vec4& color)
{
    if (m_viewer)
    {
        m_viewer->getCamera()->setClearColor(color);
    }
    requestRender();
}

osg::Vec4 OSGWidget::backgroundColor() const
{
    if (m_viewer)
    {
        return m_viewer->getCamera()->getClearColor();
    }
    return osg::Vec4();
}

void OSGWidget::resetCamera()
{
    if (!m_viewer) return;
    osgGA::CameraManipulator* manipulator = m_viewer->getCameraManipulator();
    if (!manipulator) return;

    // 统一走 home(ea, aa)：DriveManipulator 只实现了这个重载（没有
    // home(double)），用事件版才能让四种操纵器的 Space/Home 行为一致。
    osg::ref_ptr<osgGA::GUIEventAdapter> event = new osgGA::GUIEventAdapter;
    event->setEventType(osgGA::GUIEventAdapter::FRAME);
    event->setWindowWidth(std::max(1, width()));
    event->setWindowHeight(std::max(1, height()));
    manipulator->home(*event, *m_viewer);
    requestRender();
}

void OSGWidget::setManipulatorType(ManipulatorType type)
{
    if (!m_viewer) return;

    osgGA::CameraManipulator* manipulator = nullptr;
    switch (type)
    {
    case Flight:  manipulator = new osgGA::FlightManipulator;  break;
    case Drive:   manipulator = new osgGA::DriveManipulator;   break;
    case Terrain: manipulator = new osgGA::TerrainManipulator; break;
    case Trackball:
    default:      manipulator = new osgGA::TrackballManipulator; break;
    }

    // 新操纵器需要先拿到场景节点才能算出合适的 home 视点；resetPosition=true
    // 让它立即 home 到包围球外侧，否则切换后相机会停在上一操纵器的位置。
    manipulator->setNode(m_viewer->getSceneData());
    m_viewer->setCameraManipulator(manipulator, true);

    m_manipulatorType = type;
    requestRender();
    emit manipulatorChanged(type);
}

void OSGWidget::fitToView()
{
    if (!m_viewer || !m_viewer->getSceneData())
        return;

    // 只对模型本体取景（排除高亮/线框叠加层），否则包围球会被覆盖层撑大。
    // 多模型时 m_modelRoot 为空，退回内容根（而不是含 RTT 相机的包装层）。
    const osg::BoundingBox bb = sceneBounds();

    osg::Camera* camera = m_viewer->getCamera();
    // 轨迹球属于 OrbitManipulator 家族，支持 setCenter/setDistance；
    // Flight/Drive/Terrain 没有同样的取景接口，回退到操纵器自己的 home 视点。
    auto* manipulator =
        dynamic_cast<osgGA::OrbitManipulator*>(m_viewer->getCameraManipulator());

    if (!bb.valid() || !camera || !manipulator)
    {
        resetCamera();
        return;
    }

    const osg::Vec3d center = bb.center();
    double radius = bb.radius();
    if (!(radius > 0.0))
        radius = 1.0;

    // 视场固定按 45° 计算：正交投影也用等效视场反推距离，两种投影下取景一致
    constexpr double kFovYDegrees = 45.0;
    const osg::Viewport* viewport = camera->getViewport();
    const double aspectRatio =
        (viewport && viewport->height() > 0.0) ? viewport->width() / viewport->height() : 1.0;

    // 取“包围球在垂直/水平视场中都完整可见”的距离，再留 15% 余量，
    // 避免大尺寸模型或宽视口下模型被裁切。
    const double vTan = std::tan(osg::DegreesToRadians(kFovYDegrees) * 0.5);
    const double hTan = vTan * ((aspectRatio > 0.0) ? aspectRatio : 1.0);
    const double fitTan = std::max(1e-6, std::min(vTan, hTan));
    const double distance = radius / fitTan * 1.15;

    // 先回到默认朝向，再把视点对准包围球中心
    manipulator->home(0.0);
    manipulator->setCenter(center);
    manipulator->setDistance(distance);

    // 立即应用新视点，下一帧就能看到完整模型
    camera->setViewMatrix(manipulator->getInverseMatrix());
    if (m_orthographic)
        applyProjection();

    requestRender();
}

// ---------------------------------------------------------------------------
// 标准视图 / 正交投影
// ---------------------------------------------------------------------------

void OSGWidget::refreshSceneBounds() const
{
    m_sceneBounds = osg::BoundingBox();
    m_sceneBoundsValid = false;

    if (!m_viewer)
        return;

    osg::Node* target = m_modelRoot.valid() ? m_modelRoot.get()
                      : (m_sceneContent.valid() ? m_sceneContent.get() : nullptr);
    if (!target)
        return;

    osg::ComputeBoundsVisitor boundsVisitor;
    boundsVisitor.setTraversalMask(~HIGHLIGHT_NODE_MASK);
    target->accept(boundsVisitor);
    m_sceneBounds = boundsVisitor.getBoundingBox();
    m_sceneBoundsValid = m_sceneBounds.valid();
}

osg::BoundingBox OSGWidget::sceneBounds() const
{
    if (!m_sceneBoundsValid)
        refreshSceneBounds();
    return m_sceneBounds;
}

void OSGWidget::setStandardView(StandardView view)
{
    if (!m_viewer || !m_viewer->getCamera())
        return;

    osg::Camera* camera = m_viewer->getCamera();
    const osg::BoundingBox bb = sceneBounds();
    if (!bb.valid())
        return;

    const osg::Vec3d center = bb.center();
    double radius = bb.radius();
    if (!(radius > 0.0))
        radius = 1.0;

    // 视线方向（相机 → 模型）与世界上方向；顶/底视图换用 Y 轴做上方向
    osg::Vec3d direction(0.0, -1.0, 0.0);
    osg::Vec3d up(0.0, 0.0, 1.0);
    switch (view)
    {
    case BackView:   direction.set(0.0, 1.0, 0.0); break;
    case LeftView:   direction.set(-1.0, 0.0, 0.0); break;
    case RightView:  direction.set(1.0, 0.0, 0.0); break;
    case TopView:    direction.set(0.0, 0.0, 1.0);  up.set(0.0, 1.0, 0.0); break;
    case BottomView: direction.set(0.0, 0.0, -1.0); up.set(0.0, 1.0, 0.0); break;
    case IsometricView:
        direction.set(1.0, -1.0, 1.0);
        direction.normalize();
        break;
    case FrontView:
    default:
        break;
    }

    constexpr double kFovYDegrees = 45.0;
    const double halfTan = std::tan(osg::DegreesToRadians(kFovYDegrees) * 0.5);
    const double distance = radius / halfTan * 1.15;
    const osg::Vec3d eye = center + direction * distance;

    // setTransformation(eye, center, up) 在 StandardManipulator 上，
    // CameraManipulator 基类只有 getInverseMatrix；非 Standard 家族
    // （Flight/Drive）直接写相机视图矩阵
    bool applied = false;
    if (auto* standard =
            dynamic_cast<osgGA::StandardManipulator*>(m_viewer->getCameraManipulator()))
    {
        standard->setTransformation(eye, center, up);
        camera->setViewMatrix(standard->getInverseMatrix());
        applied = true;
    }
    if (!applied)
        camera->setViewMatrix(osg::Matrixd::lookAt(eye, center, up));

    if (m_orthographic)
        applyProjection();

    requestRender();
    emit standardViewChanged(view);
}

void OSGWidget::setOrthographicProjection(bool enabled)
{
    if (m_orthographic == enabled)
        return;

    m_orthographic = enabled;
    applyProjection();
    requestRender();
    emit orthographicChanged(enabled);
}

osg::Matrixd OSGWidget::projectionMatrixFor(double aspect) const
{
    constexpr double kFovYDegrees = 45.0;
    const double safeAspect = (aspect > 0.0) ? aspect : 1.0;

    osg::Matrixd projection;
    if (!m_orthographic)
    {
        projection.makePerspective(kFovYDegrees, safeAspect, 0.001, 100000.0);
        return projection;
    }

    // 正交：按“相机到模型中心”的视距把等效 45° 视场换算成高度，
    // 这样滚轮缩放（改变视距）依然能放大/缩小画面。
    const osg::BoundingBox bb = sceneBounds();
    osg::Vec3d center(0.0, 0.0, 0.0);
    double radius = 1.0;
    if (bb.valid())
    {
        center = bb.center();
        radius = std::max(1e-6, static_cast<double>(bb.radius()));
    }

    osg::Vec3d eye(0.0, 0.0, 0.0);
    if (m_viewer && m_viewer->getCamera())
        eye = osg::Matrixd::inverse(m_viewer->getCamera()->getViewMatrix()).getTrans();

    double distance = (center - eye).length();
    if (!(distance > 0.0))
        distance = radius * 3.0;

    const double halfHeight = distance * std::tan(osg::DegreesToRadians(kFovYDegrees) * 0.5);
    const double halfWidth = halfHeight * safeAspect;
    const double nearPlane = std::max(1e-3, distance - radius * 4.0);
    const double farPlane = distance + radius * 4.0;
    projection.makeOrtho(-halfWidth, halfWidth, -halfHeight, halfHeight, nearPlane, farPlane);
    return projection;
}

void OSGWidget::applyProjection()
{
    if (!m_viewer || !m_viewer->getCamera())
        return;

    const qreal pixelRatio = devicePixelRatioF();
    const double pixelW = std::max(1.0, static_cast<double>(width()) * pixelRatio);
    const double pixelH = std::max(1.0, static_cast<double>(height()) * pixelRatio);
    m_viewer->getCamera()->setProjectionMatrix(projectionMatrixFor(pixelW / pixelH));
}

// ---------------------------------------------------------------------------
// 剖切面
// ---------------------------------------------------------------------------

bool OSGWidget::sectionPlanePosition(double* outValue) const
{
    if (!outValue)
        return false;

    const osg::BoundingBox bb = sceneBounds();
    if (!bb.valid())
        return false;

    const int axis = static_cast<int>(m_sectionAxis);
    const double minValue = (axis == 0) ? bb.xMin() : (axis == 1 ? bb.yMin() : bb.zMin());
    const double maxValue = (axis == 0) ? bb.xMax() : (axis == 1 ? bb.yMax() : bb.zMax());
    *outValue = minValue + (maxValue - minValue) * m_sectionOffset;
    return true;
}

void OSGWidget::setSectionEnabled(bool enabled)
{
    m_sectionEnabled = enabled;
    requestRender();
}

void OSGWidget::setSectionAxis(SectionAxis axis)
{
    m_sectionAxis = axis;
    requestRender();
}

void OSGWidget::setSectionOffset(double ratio)
{
    m_sectionOffset = std::max(0.0, std::min(1.0, ratio));
    requestRender();
}

void OSGWidget::setSectionFlipped(bool flipped)
{
    m_sectionFlipped = flipped;
    requestRender();
}

void OSGWidget::updateSectionPlane()
{
    if (!m_sceneContent.valid() || !m_viewer || !m_viewer->getCamera())
        return;

    osg::StateSet* stateset = m_sceneContent->getOrCreateStateSet();
    double planeValue = 0.0;
    if (!m_sectionEnabled || !sectionPlanePosition(&planeValue))
    {
        // 关闭后保留属性但停用该通道；重新开启时下一帧会再下发平面
        stateset->setMode(GL_CLIP_PLANE0, osg::StateAttribute::OFF);
        m_clipPlaneCurrent = nullptr;
        return;
    }

    const osg::BoundingBox bb = sceneBounds();
    const int axis = static_cast<int>(m_sectionAxis);
    osg::Vec3d normal(0.0, 0.0, 0.0);
    normal[axis] = m_sectionFlipped ? -1.0 : 1.0;
    osg::Vec3d point = bb.center();
    point[axis] = planeValue;

    // glClipPlane 的方程只在眼坐标系下有效，必须逐帧按当前视图矩阵换算
    osg::Matrixd view = m_viewer->getCamera()->getViewMatrix();
    if (osgGA::CameraManipulator* manipulator = m_viewer->getCameraManipulator())
        view = manipulator->getInverseMatrix();

    osg::Vec3d eyeNormal = osg::Matrixd::transform3x3(normal, view);
    if (!(eyeNormal.length() > 1e-12))
        return;
    eyeNormal.normalize();
    const osg::Vec3d eyePoint = osg::Matrixd::transform3x3(point, view) + view.getTrans();
    const double eyeOffset = -(eyeNormal * eyePoint);

    // OSG 的 State 用指针比较判断属性是否变化，原地改系数不会再 apply()，
    // 因此两个 ClipPlane 对象交替下发
    osg::ClipPlane* next = (m_clipPlaneCurrent == m_clipPlaneA.get())
                               ? m_clipPlaneB.get()
                               : m_clipPlaneA.get();
    if (!next)
        return;

    next->setClipPlane(eyeNormal.x(), eyeNormal.y(), eyeNormal.z(), eyeOffset);
    stateset->setAttributeAndModes(next, osg::StateAttribute::ON);
    m_clipPlaneCurrent = next;
}

// ---------------------------------------------------------------------------
// 测量
// ---------------------------------------------------------------------------

void OSGWidget::setMeasureMode(MeasureMode mode)
{
    if (m_measureMode == mode)
        return;

    m_measureMode = mode;
    if (mode == NoMeasure)
    {
        unsetCursor();
        // 退出时结束未完成的多边形；只落了一半的距离/角度直接丢弃，
        // 否则退出后还会留着半截标注
        finishMeasureArea();
        while (!m_measureItems.empty() && !m_measureItems.back().complete)
            m_measureItems.pop_back();
    }
    else
    {
        setCursor(Qt::CrossCursor);
    }

    syncMeasureOverlay();
    requestRender();
    emit measureModeChanged(mode);
}

void OSGWidget::clearMeasurements()
{
    m_measureItems.clear();
    syncMeasureOverlay();
    requestRender();
}

void OSGWidget::syncMeasureOverlay()
{
    if (!m_measureOverlay)
        return;

    // 只有真的需要画标注时才显示叠加层：隐藏的子控件完全不参与合成，
    // 退出测量后 GL 画面不会再被一块空白 widget 盖住（退出后花屏的主因）
    const bool needed = m_measureMode != NoMeasure || !m_measureItems.empty();
    if (!needed)
    {
        m_measureOverlay->hide();
        return;
    }

    // 叠加层不会自己跟随父控件尺寸：窗口/全屏尺寸变化后必须重新铺满，
    // 否则覆盖区域错位，既画不到边也会遮挡一部分 GL 画面
    if (m_measureOverlay->geometry() != rect())
        m_measureOverlay->setGeometry(rect());
    if (!m_measureOverlay->isVisible())
        m_measureOverlay->show();
    m_measureOverlay->raise();
    m_measureOverlay->update();
}

void OSGWidget::addMeasurePointAt(int x, int y)
{
    osg::ref_ptr<osgUtil::LineSegmentIntersector> intersector = intersectSceneAt(x, y);
    if (!intersector)
        return;

    osg::Vec3d point;
    if (!PickService::firstWorldPoint(*intersector, &point))
        return;   // 点到空白处：忽略，不产生测量点

    addMeasurePoint(point);
}

bool OSGWidget::addMeasurePoint(const osg::Vec3d& world)
{
    if (m_measureMode == NoMeasure)
        return false;

    if (m_measureItems.empty() || m_measureItems.back().complete)
    {
        MeasureItem item;
        item.mode = m_measureMode;
        m_measureItems.push_back(item);
    }

    MeasureItem& item = m_measureItems.back();
    if (item.mode != m_measureMode)
    {
        item.mode = m_measureMode;
        item.points.clear();
        item.complete = false;
    }

    // 双击会带来两次落点：与上一个点重合时直接忽略
    if (!item.points.empty() && (item.points.back() - world).length() < 1e-9)
        return false;

    item.points.push_back(world);

    const std::size_t count = item.points.size();
    if ((item.mode == MeasureDistance && count >= 2)
        || (item.mode == MeasureAngle && count >= 3))
    {
        item.complete = true;
    }

    if (m_measureOverlay)
        m_measureOverlay->update();
    requestRender();
    return true;
}

void OSGWidget::finishMeasureArea()
{
    if (m_measureItems.empty())
        return;

    MeasureItem& item = m_measureItems.back();
    if (item.complete || item.mode != MeasureArea)
        return;

    if (item.points.size() >= 3)
        item.complete = true;
    else
        item.points.clear();   // 点太少（误双击）直接丢弃

    if (m_measureOverlay)
        m_measureOverlay->update();
    requestRender();
}

bool OSGWidget::projectWorldToWidget(const osg::Vec3d& world, QPointF* out) const
{
    if (!out || !m_viewer || !m_viewer->getCamera())
        return false;

    osg::Camera* camera = m_viewer->getCamera();
    const osg::Viewport* viewport = camera->getViewport();
    if (!viewport || viewport->width() <= 0.0 || viewport->height() <= 0.0)
        return false;

    const osg::Matrixd mvpw =
        camera->getViewMatrix() * camera->getProjectionMatrix() * viewport->computeWindowMatrix();

    // osg 采用行向量约定：p' = p * MVPW，再除以 w 得到窗口坐标（原点左下）
    const double x = mvpw(0, 0) * world.x() + mvpw(1, 0) * world.y()
                   + mvpw(2, 0) * world.z() + mvpw(3, 0);
    const double y = mvpw(0, 1) * world.x() + mvpw(1, 1) * world.y()
                   + mvpw(2, 1) * world.z() + mvpw(3, 1);
    const double w = mvpw(0, 3) * world.x() + mvpw(1, 3) * world.y()
                   + mvpw(2, 3) * world.z() + mvpw(3, 3);
    if (!(w > 1e-9))
        return false;   // 在相机背后

    const qreal pixelRatio = devicePixelRatioF();
    out->setX((x / w) / pixelRatio);
    out->setY((viewport->height() - y / w) / pixelRatio);
    return true;
}

void OSGWidget::paintMeasurements(QPainter& painter) const
{
    if (m_measureItems.empty())
        return;

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing, true);

    const QColor lineColor(255, 196, 0);
    const QColor pointColor(255, 96, 0);

    QFont font = painter.font();
    if (font.pointSizeF() > 0.0)
        font.setPointSizeF(std::max(8.0, font.pointSizeF()));
    else
        font.setPixelSize(12);
    font.setBold(true);
    painter.setFont(font);

    auto drawLabel = [&painter](const QPointF& anchor, const QString& text) {
        const QFontMetricsF metrics(painter.font());
        const QRectF textRect = metrics.boundingRect(text);
        const QRectF box(anchor.x() + 10.0, anchor.y() - textRect.height() - 10.0,
                         textRect.width() + 10.0, textRect.height() + 6.0);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(0, 0, 0, 170));
        painter.drawRoundedRect(box, 3.0, 3.0);
        painter.setPen(QColor(255, 255, 255));
        painter.drawText(QPointF(box.left() + 5.0, box.top() + textRect.height() - 1.0), text);
    };

    for (const MeasureItem& item : m_measureItems)
    {
        std::vector<QPointF> screen;
        screen.reserve(item.points.size());
        bool anyVisible = false;
        for (const osg::Vec3d& world : item.points)
        {
            QPointF point;
            if (projectWorldToWidget(world, &point))
            {
                anyVisible = anyVisible || rect().contains(point.toPoint());
                screen.push_back(point);
            }
            else
            {
                screen.emplace_back(-1.0e5, -1.0e5);   // 相机背后的点退到画布外
            }
        }
        if (screen.empty())
            continue;

        painter.setPen(QPen(lineColor, 1.6));
        painter.setBrush(Qt::NoBrush);
        for (std::size_t i = 1; i < screen.size(); ++i)
            painter.drawLine(screen[i - 1], screen[i]);
        if (item.mode == MeasureArea && item.complete && screen.size() >= 3)
            painter.drawLine(screen.back(), screen.front());

        painter.setPen(Qt::NoPen);
        painter.setBrush(pointColor);
        for (const QPointF& point : screen)
            painter.drawEllipse(point, 3.2, 3.2);
        painter.setBrush(Qt::NoBrush);

        if (!anyVisible)
            continue;

        if (item.mode == MeasureDistance)
        {
            for (std::size_t i = 1; i < item.points.size(); ++i)
            {
                const double length =
                    MeasureMath::distance(item.points[i - 1], item.points[i]);
                drawLabel((screen[i - 1] + screen[i]) * 0.5, QString::number(length, 'f', 2));
            }
            if (item.complete && item.points.size() > 2)
            {
                drawLabel(screen.back(),
                          tr("total %1").arg(MeasureMath::polylineLength(item.points), 0, 'f', 2));
            }
        }
        else if (item.mode == MeasureAngle && item.points.size() >= 3)
        {
            const double angle =
                MeasureMath::angleDegrees(item.points[0], item.points[1], item.points[2]);
            drawLabel(screen[1], QString::fromUtf8("%1\u00b0").arg(angle, 0, 'f', 1));
        }
        else if (item.mode == MeasureArea && item.complete && item.points.size() >= 3)
        {
            const double area = MeasureMath::polygonArea(item.points);
            QPointF center;
            if (projectWorldToWidget(MeasureMath::polygonCentroid(item.points), &center))
                drawLabel(center, QString::number(area, 'f', 2));
        }
    }

    painter.restore();
}

// ---------------------------------------------------------------------------
// 离屏出图
// ---------------------------------------------------------------------------

bool OSGWidget::renderToImage(int width, int height, const osg::Vec4& clearColor,
                              osg::Image** outImage)
{
    if (outImage)
        *outImage = nullptr;
    if (!outImage || width <= 0 || height <= 0)
        return false;
    if (!m_viewer || !m_viewer->getCamera() || !m_sceneWrapper.valid()
        || !m_sceneContent.valid() || !isValid())
        return false;

    osg::Camera* mainCamera = m_viewer->getCamera();
    if (!mainCamera->getGraphicsContext())
        return false;

    // 出图期间停止定时器，避免与 paintGL 的帧交错
    m_timer.stop();
    makeCurrent();

    // 内容根可能挂在后处理的 RTT 相机下，先摘下来再挂到出图相机
    osg::Group* previousParent =
        m_sceneContent->getNumParents() > 0 ? m_sceneContent->getParent(0) : nullptr;
    if (previousParent)
        previousParent->removeChild(m_sceneContent.get());

    // 离屏相机配置与 PostProcessManager 的 RTT 相机保持一致：作为场景子节点、
    // 不单独指定 graphicsContext（渲染时沿用当前上下文）。
    osg::ref_ptr<osg::Camera> camera = new osg::Camera;
    camera->setName("OffscreenRender");
    camera->setViewport(new osg::Viewport(0, 0, width, height));
    camera->setRenderOrder(osg::Camera::PRE_RENDER, -100);
    camera->setRenderTargetImplementation(osg::Camera::FRAME_BUFFER_OBJECT);
    camera->setReferenceFrame(osg::Transform::ABSOLUTE_RF);
    camera->setAllowEventFocus(false);
    camera->setViewMatrix(mainCamera->getViewMatrix());
    camera->setClearColor(clearColor);
    camera->setClearMask(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    // 自行按场景包围球定近远平面，避免 CullVisitor 在小尺寸视口上重算
    camera->setComputeNearFarMode(osg::CullSettings::DO_NOT_COMPUTE_NEAR_FAR);

    {
        osg::Matrixd projection = projectionMatrixFor(static_cast<double>(width) / height);
        const osg::Vec3d eye =
            osg::Matrixd::inverse(mainCamera->getViewMatrix()).getTrans();
        const osg::BoundingSphere bs = m_sceneContent->getBound();
        const osg::Vec3d center(bs.center().x(), bs.center().y(), bs.center().z());
        const double radius = std::max(1e-6, static_cast<double>(bs.radius()));
        const double distance = std::max(radius, static_cast<double>((center - eye).length()));
        double znear = std::max(1e-3, distance - radius * 2.0);
        double zfar = distance + radius * 2.0;
        TightNearClamp::adjust(projection, znear, zfar);
        camera->setProjectionMatrix(projection);
    }

    osg::ref_ptr<osg::Image> image = new osg::Image;
    image->allocateImage(width, height, 1, GL_RGBA, GL_UNSIGNED_BYTE);
    image->setInternalTextureFormat(GL_RGBA8);
    image->setOrigin(osg::Image::BOTTOM_LEFT);
    camera->attach(osg::Camera::COLOR_BUFFER0, image.get());

    // 只有颜色附件时深度测试没有缓冲可用，遮挡关系会错乱，必须显式挂深度纹理。
    // 纹理必须给出尺寸：无存储的纹理挂到 FBO 会让帧缓冲不完整，OSG 会退回
    // 窗口帧缓冲渲染，readPixels 拿到的就是屏幕的一角而不是离屏画面。
    osg::ref_ptr<osg::Texture2D> depthTexture = new osg::Texture2D;
    depthTexture->setTextureSize(width, height);
    depthTexture->setInternalFormat(GL_DEPTH_COMPONENT24);
    depthTexture->setSourceFormat(GL_DEPTH_COMPONENT);
    depthTexture->setSourceType(GL_UNSIGNED_INT);
    depthTexture->setFilter(osg::Texture2D::MIN_FILTER, osg::Texture2D::NEAREST);
    depthTexture->setFilter(osg::Texture2D::MAG_FILTER, osg::Texture2D::NEAREST);
    depthTexture->setWrap(osg::Texture2D::WRAP_S, osg::Texture2D::CLAMP_TO_EDGE);
    depthTexture->setWrap(osg::Texture2D::WRAP_T, osg::Texture2D::CLAMP_TO_EDGE);
    depthTexture->setResizeNonPowerOfTwoHint(false);
    camera->attach(osg::Camera::DEPTH_BUFFER, depthTexture.get());

    camera->addChild(m_sceneContent.get());
    m_sceneWrapper->addChild(camera.get());

    // 渲一帧：离屏相机在 PRE_RENDER 阶段把内容写进 image
    m_viewer->frame();

    camera->removeChild(m_sceneContent.get());
    m_sceneWrapper->removeChild(camera.get());
    if (previousParent)
        previousParent->addChild(m_sceneContent.get());

    doneCurrent();

    *outImage = image.release();
    requestRender();
    return true;
}

void OSGWidget::setLightEnabled(bool enabled)
{
    m_lightEnabled = enabled;
    if (m_viewer && m_viewer->getCamera())
    {
        osg::StateSet* ss = m_viewer->getCamera()->getOrCreateStateSet();
        ss->setMode(GL_LIGHTING, enabled ? osg::StateAttribute::ON : osg::StateAttribute::OFF);
        ss->setMode(GL_LIGHT0, enabled ? osg::StateAttribute::ON : osg::StateAttribute::OFF);
    }
    requestRender();
    emit lightEnabledChanged(enabled);
}

void OSGWidget::setTextureEnabled(bool enabled)
{
    m_textureEnabled = enabled;
    applyTextureMode();
    requestRender();
    emit textureEnabledChanged(enabled);
}

void OSGWidget::applyTextureMode()
{
    if (!m_sceneContent.valid()) return;

    // 与 osgGA::StateSetManipulator::setTextureEnabled 相同的做法：在模型内容
    // 根上关掉前 8 个纹理单元的 GL_TEXTURE_2D。开启时移除该模式，让模型自带的
    // Texture2D 属性重新生效。
    osg::StateSet* rootSS = m_sceneContent->getOrCreateStateSet();
    for (unsigned int unit = 0; unit < 8; ++unit)
    {
        if (m_textureEnabled)
            rootSS->removeTextureMode(unit, GL_TEXTURE_2D);
        else
            rootSS->setTextureMode(unit, GL_TEXTURE_2D, osg::StateAttribute::OFF);
    }
}

void OSGWidget::setBackfaceDrawingEnabled(bool enabled)
{
    m_backfaceDrawingEnabled = enabled;
    applyBackfaceMode();
    requestRender();
    emit backfaceDrawingEnabledChanged(enabled);
}

void OSGWidget::applyBackfaceMode()
{
    if (!m_sceneContent.valid()) return;

    // 开启背面绘制 = 不做背面剔除（正反两面都画，OSG 的默认观感）；
    // 关闭背面绘制 = 只画正面（cull back）。
    osg::StateSet* rootSS = m_sceneContent->getOrCreateStateSet();
    if (m_backfaceDrawingEnabled)
    {
        rootSS->setMode(GL_CULL_FACE, osg::StateAttribute::OFF);
    }
    else
    {
        rootSS->setAttributeAndModes(new osg::CullFace(osg::CullFace::BACK),
                                     osg::StateAttribute::ON);
    }
}

void OSGWidget::setOffscreenFramebufferEnabled(bool enabled)
{
    if (m_offscreenFramebuffer == enabled) return;
    m_offscreenFramebuffer = enabled;

    if (m_postProcess && m_sceneWrapper.valid() && m_sceneContent.valid())
    {
        if (enabled)
            ensurePostProcessInitialized();   // 零特效时也跑一趟 RTT
        else if (!m_postProcess->hasEnabledEffects())
            m_postProcess->detach(m_sceneWrapper.get());
    }

    requestRender();
    emit offscreenFramebufferChanged(enabled);
}

void OSGWidget::setLightPosition(const osg::Vec4& pos)
{
    if (m_light)
    {
        m_light->setPosition(pos);
    }
    requestRender();
}

osg::Vec4 OSGWidget::lightPosition() const
{
    return m_light ? m_light->getPosition() : osg::Vec4();
}

void OSGWidget::setAmbientColor(const osg::Vec4& color)
{
    if (m_light) m_light->setAmbient(color);
    requestRender();
}

osg::Vec4 OSGWidget::ambientColor() const
{
    return m_light ? m_light->getAmbient() : osg::Vec4();
}

void OSGWidget::setDiffuseColor(const osg::Vec4& color)
{
    if (m_light) m_light->setDiffuse(color);
    requestRender();
}

osg::Vec4 OSGWidget::diffuseColor() const
{
    return m_light ? m_light->getDiffuse() : osg::Vec4();
}

void OSGWidget::setSpecularColor(const osg::Vec4& color)
{
    if (m_light) m_light->setSpecular(color);
    requestRender();
}

osg::Vec4 OSGWidget::specularColor() const
{
    return m_light ? m_light->getSpecular() : osg::Vec4();
}

void OSGWidget::setTwoSidedLighting(bool enabled)
{
    m_twoSidedLighting = enabled;
    if (m_viewer && m_viewer->getCamera())
    {
        osg::StateSet* ss = m_viewer->getCamera()->getOrCreateStateSet();
        ss->setMode(GL_LIGHT_MODEL_TWO_SIDE,
            enabled ? osg::StateAttribute::ON : osg::StateAttribute::OFF);
    }
    requestRender();
}

void OSGWidget::initializeGL()
{
    if (m_viewer)
    {
        m_viewer->realize();
    }
}

void OSGWidget::resizeGL(int width, int height)
{
    // Account for device pixel ratio (high DPI support)
    qreal pixelRatio = devicePixelRatioF();
    int pixelW = static_cast<int>(width * pixelRatio);
    int pixelH = static_cast<int>(height * pixelRatio);

    if (m_graphicsWindow)
    {
        m_graphicsWindow->resized(0, 0, pixelW, pixelH);
        m_graphicsWindow->getEventQueue()->windowResize(0, 0, pixelW, pixelH);
    }
    if (m_viewer && m_viewer->getCamera())
    {
        m_viewer->getCamera()->setViewport(new osg::Viewport(0, 0, pixelW, pixelH));
        // 透视/正交两种投影都由 applyProjection() 按当前视口宽高比生成
        applyProjection();
    }

    // 测量叠加层必须与控件同尺寸，否则投影坐标与绘制坐标不重合
    if (m_measureOverlay)
        m_measureOverlay->setGeometry(rect());

    // 后处理离屏纹理尺寸需与窗口像素同步，否则画面会被拉伸/模糊
    if (m_postProcess && m_postProcess->isInitialized())
        m_postProcess->resize(pixelW, pixelH);

    // 窗口尺寸变化后必须重新出帧（定时器可能已因静默而停摆）
    requestRender();
}

void OSGWidget::paintGL()
{
    if (m_viewer)
    {
        // Qt 管理的默认 FBO 是懒创建的，且窗口重建/调整大小时会更换 id：
        // 必须每帧同步给 OSG，否则离屏渲染结束后 RenderStage 会绑回陈旧的
        // FBO id（初始为 0），后续渲染全部落到 QOpenGLWidget 之外，画面错乱。
        if (m_graphicsWindow)
            m_graphicsWindow->setDefaultFboId(static_cast<GLuint>(defaultFramebufferObject()));

        // Ensure the viewport matches the actual widget pixel size
        qreal pixelRatio = devicePixelRatioF();
        int pixelW = static_cast<int>(this->width() * pixelRatio);
        int pixelH = static_cast<int>(this->height() * pixelRatio);
        m_viewer->getCamera()->setViewport(new osg::Viewport(0, 0, pixelW, pixelH));

        // 正交投影的半高取决于相机到模型的距离（滚轮缩放会改变它），
        // 因此不能只在 resize 时算一次，必须逐帧重算
        if (m_orthographic)
            applyProjection();

        // 剖切平面系数只在眼坐标系下有效，每帧按最新视图矩阵下发
        updateSectionPlane();

        m_viewer->frame();
        updateFPS();

        // 相机变化后测量标注位置随之改变；叠加层尺寸必须与当前视口一致
        if (m_measureOverlay && m_measureOverlay->isVisible())
        {
            if (m_measureOverlay->geometry() != rect())
                m_measureOverlay->setGeometry(rect());
            m_measureOverlay->update();
        }

        // Update pre-process time for animated effects
        if (m_preProcessManager && m_preProcessManager->hasEnabledEffects()) {
            m_preProcessTime += 0.016f;
            m_preProcessManager->updateTime(m_preProcessTime);
        }

        // Keep the RTT camera in sync with the main camera every frame so
        // orbiting/zooming stays consistent while filters are active.
        if (m_postProcess && m_postProcess->hasEnabledEffects()) {
            m_postProcessTime += 0.016f;
            m_postProcess->updateTime(m_postProcessTime);
        }
    }
}

void OSGWidget::updateFPS()
{
    if (!m_viewer || !m_viewer->getFrameStamp()) return;

    static int frameCount = 0;
    frameCount++;

    double currentTime = m_viewer->getFrameStamp()->getReferenceTime();
    if (m_lastFPSTime == 0.0)
    {
        m_lastFPSTime = currentTime;
        m_lastFrameCount = 0;
        return;
    }

    double elapsed = currentTime - m_lastFPSTime;
    if (elapsed >= 1.0)
    {
        double fps = (frameCount - m_lastFrameCount) / elapsed;
        emit fpsChanged(fps);
        m_lastFPSTime = currentTime;
        m_lastFrameCount = frameCount;
    }
}

void OSGWidget::resizeEvent(QResizeEvent* event)
{
    QOpenGLWidget::resizeEvent(event);
    // 叠加层是普通子控件，不会自动跟随视口尺寸
    syncMeasureOverlay();
}

void OSGWidget::mousePressEvent(QMouseEvent* event)
{
    if (m_graphicsWindow)
    {
        int button = 0;
        switch (event->button())
        {
        case Qt::LeftButton:  button = 1; break;
        case Qt::MiddleButton: button = 2; break;
        case Qt::RightButton: button = 3; break;
        default: break;
        }
        float x = static_cast<float>(event->position().x());
        float y = static_cast<float>(event->position().y());
        m_graphicsWindow->getEventQueue()->mouseButtonPress(x, y, button);
    }

    // Track mouse press position for click detection
    m_mousePressPos = event->pos();
    m_mouseDragged = false;

    // 按下后可能马上进入拖拽/惯性旋转，唤醒渲染循环
    requestRender();
}

void OSGWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_graphicsWindow)
    {
        int button = 0;
        switch (event->button())
        {
        case Qt::LeftButton:  button = 1; break;
        case Qt::MiddleButton: button = 2; break;
        case Qt::RightButton: button = 3; break;
        default: break;
        }
        float x = static_cast<float>(event->position().x());
        float y = static_cast<float>(event->position().y());
        m_graphicsWindow->getEventQueue()->mouseButtonRelease(x, y, button);
    }

    // 测量模式下左键落点、右键结束多边形，不参与节点拾取
    if (m_measureMode != NoMeasure)
    {
        if (event->button() == Qt::LeftButton && !m_mouseDragged)
        {
            addMeasurePointAt(static_cast<int>(event->position().x()),
                              static_cast<int>(event->position().y()));
        }
        else if (event->button() == Qt::RightButton && !m_mouseDragged)
        {
            finishMeasureArea();
        }
        m_mouseDragged = false;
        requestRender();
        return;
    }

    // Detect click (not drag) for node picking
    if (event->button() == Qt::LeftButton && !m_mouseDragged)
    {
        pickNode(static_cast<int>(event->position().x()), static_cast<int>(event->position().y()));
    }
    m_mouseDragged = false;
    requestRender();
}

void OSGWidget::mouseMoveEvent(QMouseEvent* event)
{
    if (m_graphicsWindow)
    {
        float x = static_cast<float>(event->position().x());
        float y = static_cast<float>(event->position().y());
        m_graphicsWindow->getEventQueue()->mouseMotion(x, y);
    }

    // 只有按住鼠标键移动才可能是旋转/平移拖拽；单纯悬停必须复位，
    // 否则鼠标第一次大幅移动后坐标上报会被永久抑制。
    if (event->buttons() != Qt::NoButton)
    {
        if (!m_mouseDragged)
        {
            QPoint delta = event->pos() - m_mousePressPos;
            if (delta.manhattanLength() > 4)
                m_mouseDragged = true;
        }
    }
    else
    {
        m_mouseDragged = false;
    }

    // 仅在非拖拽状态（不在旋转/平移视图）时上报光标世界坐标
    if (!m_mouseDragged)
        reportCursorPosition(static_cast<int>(event->position().x()),
                             static_cast<int>(event->position().y()));
    else
        requestRender();   // 拖拽中必须持续出帧，否则相机不动
}

void OSGWidget::wheelEvent(QWheelEvent* event)
{
    if (m_graphicsWindow)
    {
        int delta = event->angleDelta().y();
        float x = static_cast<float>(event->position().x());
        float y = static_cast<float>(event->position().y());
        // Update mouse position before scroll
        m_graphicsWindow->getEventQueue()->mouseMotion(x, y);
        m_graphicsWindow->getEventQueue()->mouseScroll(
            delta > 0 ? osgGA::GUIEventAdapter::SCROLL_UP : osgGA::GUIEventAdapter::SCROLL_DOWN);
    }
    requestRender();
}

void OSGWidget::mouseDoubleClickEvent(QMouseEvent* event)
{
    // Double click also triggers pick
    if (event->button() == Qt::LeftButton)
    {
        pickNode(static_cast<int>(event->position().x()), static_cast<int>(event->position().y()));
    }
    requestRender();
    // Pass to base for default handling
    QOpenGLWidget::mouseDoubleClickEvent(event);
}

void OSGWidget::keyPressEvent(QKeyEvent* event)
{
    const int key = osgKeyFromEvent(event);

    // 以下按键由控件自己处理：它们要么没有对应的 OSG handler（Esc/Space），
    // 要么必须改写本控件的状态（显示模式/光照/纹理/背面/帧缓冲/操纵器），
    // 交给 osgGA::StateSetManipulator 会让菜单勾选与实际渲染脱节。
    switch (key)
    {
    case osgGA::GUIEventAdapter::KEY_Escape:
        // 测量中先退出测量模式；其余情况交回主窗口（只退出全屏，不关程序）
        if (m_measureMode != NoMeasure)
        {
            setMeasureMode(NoMeasure);
            return;
        }
        emit exitRequested();
        return;

    case osgGA::GUIEventAdapter::KEY_Space:
        resetCamera();
        return;

    case 'w': cycleDisplayMode(); return;
    case 'l': setLightEnabled(!m_lightEnabled); return;
    case 't': setTextureEnabled(!m_textureEnabled); return;
    case 'b': setBackfaceDrawingEnabled(!m_backfaceDrawingEnabled); return;
    case 'e': setOffscreenFramebufferEnabled(!m_offscreenFramebuffer); return;

    case '1': setManipulatorType(Trackball); return;
    case '2': setManipulatorType(Flight);    return;
    case '3': setManipulatorType(Drive);     return;
    case '4': setManipulatorType(Terrain);   return;

    // 嵌入式 GL 窗口无法自行改尺寸：全屏/分辨率缩放交回主窗口
    case 'f': emit fullScreenToggleRequested(); return;
    case '<': emit windowSizeScaleRequested(false); return;
    case '>': emit windowSizeScaleRequested(true);  return;

    default:
        break;
    }

    int osgKey = key;
    // LODScaleHandler 用 '*'/'/'；主键盘的 '+'/'-' 是同一个意图，做成别名，
    // 这样菜单里标注的 (+)/(-) 也真的可用
    if (osgKey == '+') osgKey = '*';
    else if (osgKey == '-') osgKey = '/';

    if (osgKey != 0 && m_graphicsWindow)
    {
        m_graphicsWindow->getEventQueue()->keyPress(
            static_cast<osgGA::GUIEventAdapter::KeySymbol>(osgKey));
        // 交给 OSG handler 的按键可能触发跳帧动画（路径回放/LOD），
        // 保证渲染循环在这段时间内不会因静默而停掉
        holdContinuousRendering(15000);
        requestRender();
        return;
    }

    QOpenGLWidget::keyPressEvent(event);
}

void OSGWidget::keyReleaseEvent(QKeyEvent* event)
{
    // keyRelease 只用于对称释放 OSG 侧的按键状态；本地处理的按键不需要配对。
    int key = osgKeyFromEvent(event);
    if (key == '+' || key == '-') key = (key == '+') ? '*' : '/';

    // Esc 在 keyPressEvent 里由本控件自己消费，释放事件同样不能转给 OSG：
    // osgViewer 会把它当作“结束渲染循环”的按键（见 initViewer 里的 setKeyEventSetsDone）
    if (key == osgGA::GUIEventAdapter::KEY_Escape)
        return;

    if (key != 0 && m_graphicsWindow)
    {
        m_graphicsWindow->getEventQueue()->keyRelease(
            static_cast<osgGA::GUIEventAdapter::KeySymbol>(key));
        return;
    }

    QOpenGLWidget::keyReleaseEvent(event);
}

void OSGWidget::ensurePreProcessInitialized()
{
    if (!m_preProcessManager || !m_viewer) return;

    // 特效全部关闭时拆掉着色器：只把 effectMask 清零不够——程序还挂在
    // StateSet 上，画面会一直走特效的简化光照/纹理路径，看起来就是
    // “材质和纹理丢了”。detach 会把 PROGRAM 还原回模型原值。
    if (!m_preProcessManager->hasEnabledEffects())
    {
        if (m_preProcessManager->isAttached())
        {
            m_preProcessManager->detach();
            requestRender();
        }
        return;
    }

    if (m_preProcessManager->isAttached()) return;

    osg::Group* root = m_sceneContent.valid() ? m_sceneContent->asGroup() : nullptr;
    if (!root) return;
    m_preProcessManager->attach(root);
    requestRender();
}

void OSGWidget::ensurePostProcessInitialized()
{
    if (!m_postProcess || !m_viewer) return;
    if (!m_sceneWrapper.valid() || !m_sceneContent.valid()) return;
    if (m_postProcess->isInitialized()) return;

    // RTT 纹理尺寸要跟随实际像素尺寸（高 DPI 下 widget 逻辑尺寸偏小）
    const qreal dpr = devicePixelRatioF();
    const int pixelW = std::max(1, static_cast<int>(width()  * dpr));
    const int pixelH = std::max(1, static_cast<int>(height() * dpr));
    m_postProcess->setup(m_sceneWrapper.get(), m_sceneContent->asGroup(),
                         m_viewer.get(), pixelW, pixelH);
    requestRender();
}

void OSGWidget::forcePostProcessRefresh()
{
    if (!m_postProcess) return;

    if (m_postProcess->hasEnabledEffects() || m_offscreenFramebuffer)
    {
        ensurePostProcessInitialized();
    }
    else if (m_postProcess->isInitialized() && m_sceneWrapper.valid())
    {
        // 全部效果关闭后拆掉 RTT 链，恢复直接渲染（省一次全屏拷贝）
        m_postProcess->detach(m_sceneWrapper.get());
    }
    requestRender();
}

void OSGWidget::sendOSGKeyEvent(int key)
{
    if (m_graphicsWindow)
    {
        m_graphicsWindow->getEventQueue()->keyPress(
            static_cast<osgGA::GUIEventAdapter::KeySymbol>(key));
        m_graphicsWindow->getEventQueue()->keyRelease(
            static_cast<osgGA::GUIEventAdapter::KeySymbol>(key));

        // OSG handler 的响应可能跨多帧（相机路径回放、LOD 渐变等），
        // 它自己不会再产生 Qt 事件，因此给渲染循环一个保持窗口
        holdContinuousRendering(15000);
        requestRender();
    }
}

// ---- Node Selection and Highlighting ----

osg::ref_ptr<osgUtil::LineSegmentIntersector>
OSGWidget::intersectSceneAt(int x, int y) const
{
    // 反投影与逐节点求交都在 PickService，OSGWidget 只提供当前相机、
    // 内容根、视口尺寸与排除掩码。
    return PickService::intersect(m_viewer.get(), m_sceneContent.get(), size(),
                                  devicePixelRatioF(), x, y,
                                  ~(HIGHLIGHT_NODE_MASK | kPostFxMask));
}

void OSGWidget::reportCursorPosition(int x, int y)
{
    if (!m_viewer || !m_sceneContent.valid()) return;

    // 限制到 ~25 Hz，避免鼠标移动时每帧都做一次全场景求交
    static QElapsedTimer throttle;
    if (throttle.isValid() && throttle.elapsed() < 40)
        return;
    throttle.restart();

    osg::ref_ptr<osgUtil::LineSegmentIntersector> intersector = intersectSceneAt(x, y);
    if (!intersector) return;

    osg::Vec3d point;
    if (PickService::firstWorldPoint(*intersector, &point))
        emit cursorWorldPosition(osg::Vec3(point), true);
    else
        emit cursorWorldPosition(osg::Vec3(), false);
}

void OSGWidget::pickNode(int x, int y)
{
    if (!m_viewer || !m_sceneContent.valid()) return;

    osg::ref_ptr<osgUtil::LineSegmentIntersector> intersector = intersectSceneAt(x, y);
    if (!intersector) return;

    if (osg::Node* node = PickService::selectableNode(*intersector, m_sceneContent.get(),
                                                      HIGHLIGHT_NODE_MASK))
    {
        selectNode(node);
        emit nodeClicked(node);
        return;
    }

    // Clicked on empty space - clear selection
    clearSelection();
    emit nodeClicked(nullptr);
}

void OSGWidget::selectNode(osg::Node* node)
{
    // Unhighlight previous
    if (m_selectedNode.valid())
    {
        unhighlightNode(m_selectedNode.get());
    }

    m_selectedNode = node;

    if (node)
    {
        highlightNode(node);
    }
    requestRender();
}

void OSGWidget::clearSelection()
{
    if (m_selectedNode.valid())
    {
        unhighlightNode(m_selectedNode.get());
    }
    m_selectedNode = nullptr;
    requestRender();
}

void OSGWidget::highlightNode(osg::Node* node)
{
    if (!node || !m_overlayGroup) return;

    // 包围盒在节点自身的局部坐标系求解（Group 不套自身变换），
    // 再换算到场景覆盖层坐标（遇到内容根即停，排除相机视图矩阵）。
    const osg::BoundingBox localBB = HighlightBuilder::localBounds(node);
    if (!localBB.valid()) return;

    const osg::Matrix worldMat = HighlightBuilder::localToScene(node, m_sceneContent.get());

    osg::BoundingBox worldBB;
    for (unsigned int i = 0; i < 8; ++i)
        worldBB.expandBy(localBB.corner(i) * worldMat);

    m_highlightGeode = HighlightBuilder::buildBoundingBoxGeode(worldBB);
    m_overlayGroup->addChild(m_highlightGeode);
}

void OSGWidget::unhighlightNode(osg::Node* node)
{
    if (!m_highlightGeode || !m_overlayGroup) return;

    // Remove from the overlay group (safe: overlay group is persistent and never null)
    m_overlayGroup->removeChild(m_highlightGeode);
    m_highlightGeode = nullptr;
}

