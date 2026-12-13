#pragma once

#include <QOpenGLWidget>
#include <QTimer>
#include <QDeadlineTimer>
#include <QSizePolicy>

#include <memory>
#include <vector>

#include <osg/ref_ptr>
#include <osgViewer/GraphicsWindow>
#include <osgViewer/Viewer>
#include <osgViewer/ViewerEventHandlers>
#include <osg/Node>
#include <osg/Vec4>
#include <osg/Light>
#include <osg/Material>
#include <osg/Geode>
#include <osg/Geometry>
#include <osg/LineWidth>
#include <osg/BoundingBox>
#include <osg/ClipPlane>
#include <osg/Image>
#include <osgUtil/LineSegmentIntersector>

class PreProcessManager;
class PostProcessManager;
class MeasureOverlayWidget;
class QPainter;
class QPointF;
class QResizeEvent;

class OSGWidget : public QOpenGLWidget
{
    Q_OBJECT

public:
    explicit OSGWidget(QWidget* parent = nullptr);
    ~OSGWidget() override;

    void setSceneData(osg::Node* node);
    // 把模型追加到当前场景（打开/导入多个模型）：沿用现有的显示模式、
    // 纹理/背面绘制设置，不重置相机；场景为空时等价于 setSceneData。
    void appendSceneData(osg::Node* node);
    osg::Node* getSceneData() const;
    // 当前加载的模型原始根节点（不含高亮/线框覆盖层），导出时使用
    osg::Node* getModelRoot() const { return m_modelRoot.get(); }

    osgViewer::Viewer* getViewer() const { return m_viewer.get(); }

    enum DisplayMode
    {
        Solid = 0,
        Wireframe,
        Points,
        SolidAndWireframe
    };

    void setDisplayMode(DisplayMode mode);
    DisplayMode displayMode() const { return m_displayMode; }
    // 面 → 线框 → 点 循环（W 键与 Display Mode 菜单共用）
    void cycleDisplayMode();

    // 相机操纵器：数字键 1-4 与 View 菜单共用同一套切换逻辑
    enum ManipulatorType
    {
        Trackball = 0,   // 默认轨迹球
        Flight,
        Drive,
        Terrain
    };

    void setManipulatorType(ManipulatorType type);
    ManipulatorType manipulatorType() const { return m_manipulatorType; }

    void setBackgroundColor(const osg::Vec4& color);
    osg::Vec4 backgroundColor() const;

    void resetCamera();
    void fitToView();

    // ---- 标准视图 / 正交投影 ----
    enum StandardView
    {
        FrontView = 0,
        BackView,
        LeftView,
        RightView,
        TopView,
        BottomView,
        IsometricView
    };

    // 把相机摆到模型的正前/正后/正上等方位，距离按包围球自动取景
    void setStandardView(StandardView view);
    void setOrthographicProjection(bool enabled);
    bool isOrthographicProjection() const { return m_orthographic; }

    // 场景包围盒（排除高亮/线框覆盖层），无模型时返回无效包围盒。
    // 结果带缓存：加载/追加场景后自动失效，也可手动 invalidateSceneBounds()。
    osg::BoundingBox sceneBounds() const;
    void invalidateSceneBounds() { m_sceneBoundsValid = false; }

    // ---- 剖切面 ----
    enum SectionAxis
    {
        SectionX = 0,
        SectionY,
        SectionZ
    };

    void setSectionEnabled(bool enabled);
    bool isSectionEnabled() const { return m_sectionEnabled; }
    void setSectionAxis(SectionAxis axis);
    SectionAxis sectionAxis() const { return m_sectionAxis; }
    // 0..1：剖切面沿所选轴线在包围盒内的相对位置
    void setSectionOffset(double ratio);
    double sectionOffset() const { return m_sectionOffset; }
    void setSectionFlipped(bool flipped);
    bool isSectionFlipped() const { return m_sectionFlipped; }
    // 剖切面当前的世界坐标（滑杆旁的数值显示用）
    bool sectionPlanePosition(double* outValue) const;

    // ---- 测量（距离 / 角度 / 面积）----
    enum MeasureMode
    {
        NoMeasure = 0,
        MeasureDistance,
        MeasureAngle,
        MeasureArea
    };

    // 测量模式下左键单击模型表面拾取点；面积用右键结束多边形；
    // Esc 退出测量模式（见 keyPressEvent）。
    void setMeasureMode(MeasureMode mode);
    MeasureMode measureMode() const { return m_measureMode; }
    // 已有的测量条目数（含尚未完成的半成品）
    int measureItemCount() const { return static_cast<int>(m_measureItems.size()); }
    void clearMeasurements();

    // ---- 离屏出图 ----
    // 以指定像素尺寸离屏渲染当前视角（不含任何界面元素）。成功后
    // *outImage 由调用方接管（裸指针，引用计数为 1）。
    // clearColor 的 alpha 为 0 时输出带透明背景（PNG 有效）。
    bool renderToImage(int width, int height, const osg::Vec4& clearColor,
                       osg::Image** outImage);

    void setLightEnabled(bool enabled);
    bool isLightEnabled() const { return m_lightEnabled; }

    // 纹理 / 背面绘制开关。两者都作用在模型内容根节点上，因此后处理
    // 开启（内容被挂到 RTT 相机下）时依然生效。
    void setTextureEnabled(bool enabled);
    bool isTextureEnabled() const { return m_textureEnabled; }

    void setBackfaceDrawingEnabled(bool enabled);
    bool isBackfaceDrawingEnabled() const { return m_backfaceDrawingEnabled; }

    // 帧缓冲模式：直接渲染到窗口 ↔ 先渲染到离屏 RTT 再输出（后处理通道）
    void setOffscreenFramebufferEnabled(bool enabled);
    bool isOffscreenFramebufferEnabled() const { return m_offscreenFramebuffer; }

    void setLightPosition(const osg::Vec4& pos);
    osg::Vec4 lightPosition() const;

    void setAmbientColor(const osg::Vec4& color);
    osg::Vec4 ambientColor() const;

    void setDiffuseColor(const osg::Vec4& color);
    osg::Vec4 diffuseColor() const;

    void setSpecularColor(const osg::Vec4& color);
    osg::Vec4 specularColor() const;

    void setTwoSidedLighting(bool enabled);
    bool isTwoSidedLighting() const { return m_twoSidedLighting; }

    // Node selection and highlighting
    void selectNode(osg::Node* node);
    void clearSelection();
    osg::Node* getSelectedNode() const { return m_selectedNode.get(); }

    // Node mask for highlight overlay geodes (excluded from picking and scene tree)
    static const unsigned int HIGHLIGHT_NODE_MASK = 0x80000000u;

    // Pre-process effects
    PreProcessManager* preProcessManager() const { return m_preProcessManager; }
    void ensurePreProcessInitialized();

    // Post-process (screen-space filters)
    PostProcessManager* postProcessManager() const { return m_postProcess.get(); }
    void ensurePostProcessInitialized();
    void forcePostProcessRefresh();

    // Send a key event to OSG event handlers (ASCII key code)
    void sendOSGKeyEvent(int key);

    // 按需渲染：所有需要重绘的入口统一走这里（内部 = update() + 唤醒渲染循环）。
    // 场景静止后渲染定时器会自动停下，不再常驻 60fps 空转。
    void requestRender();
    // 在一段时间内强制保持连续出帧（毫秒）。用于相机路径回放这类
    // “自行随时间推进”的 OSG handler：它们不会再次产生 Qt 事件，
    // 若渲染循环已停摆，视觉上会卡在中途。多次调用按剩余时间累加。
    void holdContinuousRendering(int milliseconds);
    // 关闭按需渲染后恢复常驻满帧（排查显示问题时的兼容开关）
    void setOnDemandRenderingEnabled(bool enabled);
    bool isRenderLoopActive() const { return m_timer.isActive(); }

signals:
    void sceneChanged();
    void fpsChanged(double fps);
    void nodeClicked(osg::Node* node);
    // 光标射线命中场景表面时的世界坐标（valid=false 表示未命中）
    void cursorWorldPosition(const osg::Vec3& pos, bool valid);

    // 键盘触发的窗口级操作：嵌入式 GL 窗口无法自己处理，交回主窗口执行。
    // Esc 只发这个信号（测量状态下由控件自己消化），主窗口据此退出全屏，
    // 不再关闭程序。
    void exitRequested();
    void fullScreenToggleRequested();
    void windowSizeScaleRequested(bool enlarge);

    // 视图状态变化（键盘与菜单都会触发），用于同步菜单勾选状态
    void displayModeChanged(OSGWidget::DisplayMode mode);
    void manipulatorChanged(OSGWidget::ManipulatorType type);
    void lightEnabledChanged(bool enabled);
    void textureEnabledChanged(bool enabled);
    void backfaceDrawingEnabledChanged(bool enabled);
    void offscreenFramebufferChanged(bool enabled);
    void standardViewChanged(OSGWidget::StandardView view);
    void orthographicChanged(bool enabled);
    void measureModeChanged(OSGWidget::MeasureMode mode);

protected:
    void initializeGL() override;
    void resizeGL(int width, int height) override;
    void paintGL() override;

    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void initViewer();
    void setupLight();
    void updateDisplayMode();
    // Solid+Wireframe 第二遍渲染的克隆源：单模型用用户根（不含覆盖层），
    // 多模型（m_modelRoot 为空）退化为内容根里除覆盖层以外的子节点。
    osg::ref_ptr<osg::Group> wireframeSource() const;
    void applyTextureMode();
    void applyBackfaceMode();
    void updateFPS();

    // ---- 按需渲染调度 ----
    void ensureRenderLoop();
    void onRenderIdle();
    bool needsContinuousFrames() const;
    // 场景里是否有需要逐帧更新的内容（osgAnimation 骨骼/形变/动画管理器）
    static bool detectSceneAnimation(osg::Node* node);

    // ---- 相机投影 ----
    void refreshSceneBounds() const;
    // 按长宽比生成投影矩阵：透视固定 45° FOV，正交按当前视距换算高度
    osg::Matrixd projectionMatrixFor(double aspect) const;
    // 把当前投影（透视/正交）写入主相机；正交时每帧重算以跟随缩放
    void applyProjection();
    // 剖切面在眼空间中的系数需要逐帧更新（glClipPlane 只认眼坐标）
    void updateSectionPlane();

    // ---- 测量 ----
    void addMeasurePointAt(int x, int y);
    bool addMeasurePoint(const osg::Vec3d& world);
    void finishMeasureArea();
    // 叠加层与视口保持同尺寸；没有测量内容时直接隐藏，避免空叠加层
    // 覆盖在 GL 画面上（WA_NoSystemBackground 会露出未绘制的 backing store）
    void syncMeasureOverlay();
    bool projectWorldToWidget(const osg::Vec3d& world, QPointF* out) const;
    void paintMeasurements(QPainter& painter) const;

    void pickNode(int x, int y);
    void reportCursorPosition(int x, int y);
    // 将控件坐标反投影成世界射线，并从内容根做求交（绕开嵌套相机）
    osg::ref_ptr<osgUtil::LineSegmentIntersector> intersectSceneAt(int x, int y) const;
    void highlightNode(osg::Node* node);
    void unhighlightNode(osg::Node* node);

    osg::ref_ptr<osgViewer::Viewer> m_viewer;
    osg::ref_ptr<osgViewer::GraphicsWindowEmbedded> m_graphicsWindow;
    osg::ref_ptr<osg::Light> m_light;
    osg::ref_ptr<osg::StateSet> m_displayStateSet;

    // Selection state
    osg::ref_ptr<osg::Node> m_selectedNode;
    osg::ref_ptr<osg::Geode> m_highlightGeode;
    osg::ref_ptr<osg::Group> m_overlayGroup;  // Persistent overlay layer for highlight visuals
    osg::ref_ptr<osg::Group> m_wireframeOverlay;  // Lazily built second-pass wireframe (Solid+Wireframe only)
    osg::ref_ptr<osg::Node> m_modelRoot;  // The user-supplied scene root, kept so we can clone on demand

    // 场景包围盒缓存：标准视图取景、正交投影、剖切滑杆、出图都依赖它
    mutable osg::BoundingBox m_sceneBounds;
    mutable bool m_sceneBoundsValid = false;

    // 正交投影开关
    bool m_orthographic = false;

    // 剖切面：两个 ClipPlane 交替使用（OSG 按指针判断属性是否变化，
    // 原地改系数不会重新下发给 GL）
    bool m_sectionEnabled = false;
    SectionAxis m_sectionAxis = SectionZ;
    double m_sectionOffset = 0.5;
    bool m_sectionFlipped = false;
    osg::ref_ptr<osg::ClipPlane> m_clipPlaneA;
    osg::ref_ptr<osg::ClipPlane> m_clipPlaneB;
    osg::ClipPlane* m_clipPlaneCurrent = nullptr;

    // 测量：一次会话里可以累积多段测量结果
    struct MeasureItem
    {
        MeasureMode mode = MeasureDistance;
        std::vector<osg::Vec3d> points;
        bool complete = false;
    };
    MeasureMode m_measureMode = NoMeasure;
    std::vector<MeasureItem> m_measureItems;
    MeasureOverlayWidget* m_measureOverlay = nullptr;
    friend class MeasureOverlayWidget;
    // 顶层场景包装：唯一承载 RTT / 后处理相机，模型内容始终作为它的兄弟节点
    osg::ref_ptr<osg::Group> m_sceneWrapper;
    // 模型内容根（含高亮覆盖层），即 viewer 场景下第一个业务节点
    osg::ref_ptr<osg::Node> m_sceneContent;

    // Click detection for pick
    QPoint m_mousePressPos;
    bool m_mouseDragged = false;

    QTimer m_timer;       // 活动帧率（16ms）
    QTimer m_idleTimer;   // 静默检测（单次触发）：到期且无连续渲染需求时停表
    QDeadlineTimer m_continuousHold;  // holdContinuousRendering 的截止时间
    bool m_sceneHasAnimation = false;
    bool m_onDemandRendering = true;
    DisplayMode m_displayMode = Solid;
    ManipulatorType m_manipulatorType = Trackball;
    bool m_lightEnabled = true;
    bool m_twoSidedLighting = true;
    bool m_textureEnabled = true;
    bool m_backfaceDrawingEnabled = true;
    bool m_offscreenFramebuffer = false;

    // Custom handler state
    osg::ref_ptr<osg::StateSet> m_savedRootStateSet;

    // Pre-process effects
    PreProcessManager* m_preProcessManager = nullptr;
    float m_preProcessTime = 0.0f;

    // Post-process effects
    std::unique_ptr<PostProcessManager> m_postProcess;
    float m_postProcessTime = 0.0f;

    int m_lastFrameCount = 0;
    double m_lastFPSTime = 0.0;
};
