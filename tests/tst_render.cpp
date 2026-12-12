// 渲染控件测试：显示模式、光照与 handler、拾取、光标世界坐标、
// 前后处理效果、键盘快捷键与按需渲染。
//
// 由 tst_features.cpp 按模块拆分而来：公共夹具见 FeatureTestBase.h，
// 事件注入与几何构造工具见 FeatureTestSupport.h。
#include "FeatureTestBase.h"

class RenderFeatureTest : public FeatureTestBase
{
    Q_OBJECT

private slots:
    void initTestCase() { initFixture(); }
    void cleanupTestCase() { cleanupFixture(); }

    void widgetDisplayModes();
    void widgetLightingAndHandlers();
    void widgetSelection();
    void widgetPickingAndCursor();
    void widgetCursorPrePostConsistency();
    void postProcessAllEffects();
    void preProcessAllEffects();
    void viewerPickAndHover();
    void viewerKeyboardShortcuts();
    void onDemandRenderingStopsWhenIdle();
};

void RenderFeatureTest::widgetDisplayModes()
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

void RenderFeatureTest::widgetLightingAndHandlers()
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

void RenderFeatureTest::widgetSelection()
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

void RenderFeatureTest::widgetPickingAndCursor()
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

void RenderFeatureTest::widgetCursorPrePostConsistency()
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

void RenderFeatureTest::postProcessAllEffects()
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

void RenderFeatureTest::preProcessAllEffects()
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

// 3D 视图拾取：光标世界坐标与点击选中必须与渲染内容一致。
// 面板的编辑目标完全依赖这条链路（点击模型 -> nodeClicked -> setNode），
// 一旦反投影坐标错位，用户会看到“面板永远提示未选中节点”。
void RenderFeatureTest::viewerPickAndHover()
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

// 3D 视图键盘：应用级开关（w/l/t/b/e/1-4/f/</>/Esc/Space）必须真的生效，
// osgViewer 内置 handler 只负责无界面状态的按键（s/S/h/c/m/z/Z/*//）。
// 回归点：Qt->OSG 键码必须靠 text() 保留大小写，否则 'S' 被折叠成 's'，
// StatsHandler 的控制台输出与 RecordCameraPathHandler 的回放永远不可达。
void RenderFeatureTest::viewerKeyboardShortcuts()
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
        if (auto* stats = dynamic_cast<osgViewer::StatsHandler*>(handler.get())) statsHandler = stats;
        else if (auto* help = dynamic_cast<osgViewer::HelpHandler*>(handler.get())) helpHandler = help;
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

// 按需渲染：静态场景停帧，requestRender / 开关切换要能重新驱动循环
void RenderFeatureTest::onDemandRenderingStopsWhenIdle()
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

int main(int argc, char** argv)
{
    return runFeatureTests<RenderFeatureTest>(argc, argv);
}

#include "tst_render.moc"

