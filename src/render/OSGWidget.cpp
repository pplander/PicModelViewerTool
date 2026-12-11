#include "render/OSGWidget.h"
#include "render/PreProcessManager.h"
#include "render/PostProcessManager.h"

#include <QMouseEvent>
#include <QWheelEvent>
#include <QKeyEvent>
#include <QElapsedTimer>
#include <QDir>

#include <osg/DisplaySettings>
#include <osg/Geode>
#include <osg/Geometry>
#include <osg/PolygonMode>
#include <osg/PolygonOffset>
#include <osg/CullFace>
#include <osg/Material>
#include <osg/LineWidth>
#include <osg/CopyOp>
#include <osgGA/TrackballManipulator>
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

    initViewer();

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
    m_viewer->addEventHandler(new osgViewer::RecordCameraPathHandler(
        (QDir::tempPath() + QStringLiteral("/picmodelviewer_camera.path")).toStdString(), 25.0f));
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

    // Clear any existing selection highlight
    clearSelection();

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

    switch (m_displayMode)
    {
    case Solid:
        rootSS->setAttributeAndModes(new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK, osg::PolygonMode::FILL));
        break;
    case Wireframe:
        rootSS->setAttributeAndModes(new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK, osg::PolygonMode::LINE));
        break;
    case Points:
        rootSS->setAttributeAndModes(new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK, osg::PolygonMode::POINT));
        break;
    case SolidAndWireframe:
    {
        // First pass: solid fill, pushed back via polygon offset so that the
        // wireframe pass sits cleanly on top without z-fighting.
        rootSS->setAttributeAndModes(
            new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK, osg::PolygonMode::FILL));
        rootSS->setAttributeAndModes(new osg::PolygonOffset(2.0f, 2.0f));
        rootSS->setMode(GL_POLYGON_OFFSET_FILL, osg::StateAttribute::ON);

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
    osg::Node* target = m_modelRoot.valid() ? m_modelRoot.get()
                      : (m_sceneContent.valid() ? m_sceneContent.get()
                                                : m_viewer->getSceneData());
    osg::ComputeBoundsVisitor boundsVisitor;
    boundsVisitor.setTraversalMask(~HIGHLIGHT_NODE_MASK);
    target->accept(boundsVisitor);
    const osg::BoundingBox& bb = boundsVisitor.getBoundingBox();

    osg::Camera* camera = m_viewer->getCamera();
    // 只有轨迹球支持 setCenter/setDistance；Flight/Drive/Terrain 没有同样的
    // 取景接口，回退到操纵器自己的 home 视点（仍比停在旧位置安全）。
    auto* manipulator =
        dynamic_cast<osgGA::TrackballManipulator*>(m_viewer->getCameraManipulator());

    double fovy = 0.0;
    double aspectRatio = 1.0;
    double zNear = 0.0;
    double zFar = 0.0;

    // 正交投影或包围球异常时不做自动取景，回退到操纵器默认 home
    if (!bb.valid() || !camera || !manipulator ||
        !camera->getProjectionMatrixAsPerspective(fovy, aspectRatio, zNear, zFar) ||
        fovy <= 0.0)
    {
        resetCamera();
        return;
    }

    const osg::Vec3d center = bb.center();
    double radius = bb.radius();
    if (!(radius > 0.0))
        radius = 1.0;

    // 取“包围球在垂直/水平视场中都完整可见”的距离，再留 15% 余量，
    // 避免大尺寸模型或宽视口下模型被裁切。
    constexpr double kPi = 3.14159265358979323846;
    const double vTan = std::tan(fovy * kPi / 180.0 * 0.5);
    const double hTan = vTan * ((aspectRatio > 0.0) ? aspectRatio : 1.0);
    const double fitTan = std::max(1e-6, std::min(vTan, hTan));
    const double distance = radius / fitTan * 1.15;

    // 先回到默认朝向，再把视点对准包围球中心
    manipulator->home(0.0);
    manipulator->setCenter(center);
    manipulator->setDistance(distance);

    // 立即应用新视点，下一帧就能看到完整模型
    if (osg::Camera* cam = m_viewer->getCamera())
        cam->setViewMatrix(manipulator->getMatrix());

    requestRender();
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
        double aspectRatio = static_cast<double>(pixelW) / static_cast<double>(pixelH > 0 ? pixelH : 1);
        // Use auto near/far computation by setting a wide range
        // The TrackballManipulator will adjust based on scene bounding sphere
        m_viewer->getCamera()->setProjectionMatrixAsPerspective(45.0, aspectRatio, 0.001, 100000.0);
    }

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

        m_viewer->frame();
        updateFPS();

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
    if (m_preProcessManager->isAttached()) return;

    osg::Group* root = m_sceneContent.valid() ? m_sceneContent->asGroup() : nullptr;
    if (!root) return;
    m_preProcessManager->attach(root);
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
    if (!m_viewer || !m_sceneContent.valid()) return nullptr;
    osg::Camera* camera = m_viewer->getCamera();
    if (!camera || !camera->getViewport()) return nullptr;

    // 手工把窗口坐标（像素，原点左下）反投影成世界射线，再直接从内容根
    // 遍历。这条路径不依赖进入相机：后处理开启时内容挂在 RTT 相机下，
    // 从相机进入的嵌套转换实测会得到空求交。
    const qreal dpr = devicePixelRatioF();
    const double px = x * dpr;
    const double py = height() * dpr - y * dpr; // flip Y for OpenGL

    // 与 OSG 内部 clone 的矩阵堆叠顺序保持一致：window → projection → view
    osg::Matrixd matrix;
    matrix.preMult(camera->getViewport()->computeWindowMatrix());
    matrix.preMult(camera->getProjectionMatrix());
    matrix.preMult(camera->getViewMatrix());
    osg::Matrixd inverse;
    inverse.invert(matrix);

    // 不要直接用窗口 z=1（远平面）反投影：远平面点在齐次除法后会出现
    // “除零”，端点方向可能翻向反面，因此用 z=0（近平面）与 z=0.5 两个
    // 有限深度点确定射线方向。
    const osg::Vec3d nearPoint = osg::Vec3d(px, py, 0.0) * inverse;
    const osg::Vec3d midPoint  = osg::Vec3d(px, py, 0.5) * inverse;
    osg::Vec3d direction = midPoint - nearPoint;
    const double dirLength = direction.length();
    if (dirLength < 1e-12) return nullptr;
    direction *= 1.0 / dirLength;

    // 起点取相机眼点而不是近平面：自动近远平面会把 near 收紧到模型表面，
    // 从近平面出发时进入面的交点比率恰好为 0 而被丢弃，最终会把“背面”
    // 当成首次命中（坐标显示错误）。透视投影下眼点→近平面点即视线方向。
    osg::Vec3d rayOrigin = nearPoint;
    {
        double fovy = 0.0, aspect = 1.0, zNear = 0.0, zFar = 0.0;
        if (camera->getProjectionMatrixAsPerspective(fovy, aspect, zNear, zFar))
        {
            osg::Vec3d eye, lookCenter, lookUp;
            camera->getViewMatrix().getLookAt(eye, lookCenter, lookUp, 1.0);
            rayOrigin = eye;
        }
    }

    const osg::BoundingSphere sceneBound = m_sceneContent->getBound();
    const double farDistance = std::max(1000.0, static_cast<double>(sceneBound.radius()) * 100.0)
                               + (rayOrigin - sceneBound.center()).length();
    const osg::Vec3d farPoint = rayOrigin + direction * farDistance;

    osg::ref_ptr<osgUtil::LineSegmentIntersector> intersector =
        new osgUtil::LineSegmentIntersector(rayOrigin, farPoint);
    osgUtil::IntersectionVisitor iv(intersector.get());
    iv.setTraversalMask(~(HIGHLIGHT_NODE_MASK | kPostFxMask));
    m_sceneContent->accept(iv);

    return intersector;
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

    if (intersector->containsIntersections())
        emit cursorWorldPosition(intersector->getFirstIntersection().getWorldIntersectPoint(), true);
    else
        emit cursorWorldPosition(osg::Vec3(), false);
}

void OSGWidget::pickNode(int x, int y)
{
    if (!m_viewer || !m_sceneContent.valid()) return;

    osg::ref_ptr<osgUtil::LineSegmentIntersector> intersector = intersectSceneAt(x, y);
    if (!intersector) return;

    if (intersector->containsIntersections())
    {
        osgUtil::LineSegmentIntersector::Intersections& intersections = intersector->getIntersections();
        for (auto& hit : intersections)
        {
            const osg::NodePath& nodePath = hit.nodePath;
            // Walk from leaf to root, find the most specific selectable node
            // Prefer Geode or leaf nodes over intermediate Group nodes
            // so that editing material only affects the clicked sub-object
            for (int i = static_cast<int>(nodePath.size()) - 1; i >= 0; --i)
            {
                osg::Node* node = nodePath[i];
                // Skip the scene root, overlay group, highlight nodes and cameras
                if (node && node != m_sceneContent.get() &&
                    !node->asCamera() &&
                    node->getName() != "_highlight_overlay" &&
                    (node->getNodeMask() & ~HIGHLIGHT_NODE_MASK) != 0)
                {
                    selectNode(node);
                    emit nodeClicked(node);
                    return;
                }
            }
        }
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

    // Compute bounding box in the node's OWN local coordinate system.
    // For Group/Transform nodes: traverse children directly (skip the node's
    // own transform so the BB is in local space, not parent space).
    // For leaf nodes (Geode etc.): accept the node directly.
    osg::ComputeBoundsVisitor cbv;
    cbv.setTraversalMask(~HIGHLIGHT_NODE_MASK);

    osg::Group* group = node->asGroup();
    if (group)
    {
        for (unsigned int i = 0; i < group->getNumChildren(); ++i)
        {
            osg::Node* child = group->getChild(i);
            if ((child->getNodeMask() & ~HIGHLIGHT_NODE_MASK) != 0)
                child->accept(cbv);
        }
    }
    else
    {
        node->accept(cbv);
    }

    osg::BoundingBox localBB = cbv.getBoundingBox();
    if (!localBB.valid()) return;

    // Build the world matrix from the node's local space to the scene root
    // (explicitly exclude the camera's view matrix by stopping at scene root).
    osg::Matrix worldMat;
    worldMat.makeIdentity();
    {
        osg::Node* root = m_sceneContent.get();
        std::vector<osg::Transform*> transforms;
        for (osg::Node* cur = node; cur && cur != root; )
        {
            osg::Transform* xform = dynamic_cast<osg::Transform*>(cur);
            if (xform)
                transforms.push_back(xform);
            cur = (cur->getNumParents() > 0) ? cur->getParent(0) : nullptr;
        }
        // Apply root-to-node order (reverse of the collected path)
        for (auto it = transforms.rbegin(); it != transforms.rend(); ++it)
            (*it)->computeLocalToWorldMatrix(worldMat, nullptr);
    }

    // Transform local bounds to world space (overlay group coordinates)
    osg::BoundingBox worldBB;
    for (unsigned int i = 0; i < 8; ++i)
        worldBB.expandBy(localBB.corner(i) * worldMat);

    m_highlightGeode = createBoundingBoxGeode(worldBB);
    m_overlayGroup->addChild(m_highlightGeode);
}

void OSGWidget::unhighlightNode(osg::Node* node)
{
    if (!m_highlightGeode || !m_overlayGroup) return;

    // Remove from the overlay group (safe: overlay group is persistent and never null)
    m_overlayGroup->removeChild(m_highlightGeode);
    m_highlightGeode = nullptr;
}

osg::Geode* OSGWidget::createBoundingBoxGeode(const osg::BoundingBox& bb)
{
    osg::Geode* geode = new osg::Geode;
    geode->setNodeMask(HIGHLIGHT_NODE_MASK);

    float xmin = bb.xMin(), xmax = bb.xMax();
    float ymin = bb.yMin(), ymax = bb.yMax();
    float zmin = bb.zMin(), zmax = bb.zMax();

    // 12 edges of a box (24 vertices for GL_LINES)
    osg::ref_ptr<osg::Vec3Array> verts = new osg::Vec3Array;
    // Bottom face
    verts->push_back(osg::Vec3(xmin,ymin,zmin)); verts->push_back(osg::Vec3(xmax,ymin,zmin));
    verts->push_back(osg::Vec3(xmax,ymin,zmin)); verts->push_back(osg::Vec3(xmax,ymax,zmin));
    verts->push_back(osg::Vec3(xmax,ymax,zmin)); verts->push_back(osg::Vec3(xmin,ymax,zmin));
    verts->push_back(osg::Vec3(xmin,ymax,zmin)); verts->push_back(osg::Vec3(xmin,ymin,zmin));
    // Top face
    verts->push_back(osg::Vec3(xmin,ymin,zmax)); verts->push_back(osg::Vec3(xmax,ymin,zmax));
    verts->push_back(osg::Vec3(xmax,ymin,zmax)); verts->push_back(osg::Vec3(xmax,ymax,zmax));
    verts->push_back(osg::Vec3(xmax,ymax,zmax)); verts->push_back(osg::Vec3(xmin,ymax,zmax));
    verts->push_back(osg::Vec3(xmin,ymax,zmax)); verts->push_back(osg::Vec3(xmin,ymin,zmax));
    // Vertical edges
    verts->push_back(osg::Vec3(xmin,ymin,zmin)); verts->push_back(osg::Vec3(xmin,ymin,zmax));
    verts->push_back(osg::Vec3(xmax,ymin,zmin)); verts->push_back(osg::Vec3(xmax,ymin,zmax));
    verts->push_back(osg::Vec3(xmax,ymax,zmin)); verts->push_back(osg::Vec3(xmax,ymax,zmax));
    verts->push_back(osg::Vec3(xmin,ymax,zmin)); verts->push_back(osg::Vec3(xmin,ymax,zmax));

    osg::ref_ptr<osg::Vec4Array> colors = new osg::Vec4Array;
    colors->push_back(osg::Vec4(0.3f, 0.6f, 1.0f, 1.0f));  // Blue highlight color

    osg::ref_ptr<osg::Geometry> geom = new osg::Geometry;
    geom->setVertexArray(verts);
    geom->setColorArray(colors, osg::Array::BIND_OVERALL);
    geom->addPrimitiveSet(new osg::DrawArrays(osg::PrimitiveSet::LINES, 0, 24));
    geom->setUseDisplayList(false);

    geode->addDrawable(geom);

    // StateSet: unlit blue lines, render on top
    osg::StateSet* ss = geode->getOrCreateStateSet();
    ss->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    ss->setAttributeAndModes(new osg::LineWidth(2.0f), osg::StateAttribute::ON);
    ss->setMode(GL_DEPTH_TEST, osg::StateAttribute::ON);
    osg::PolygonOffset* po = new osg::PolygonOffset(-1.0f, -1.0f);
    ss->setAttributeAndModes(po, osg::StateAttribute::ON);
    ss->setRenderBinDetails(11, "RenderBin");

    return geode;
}
