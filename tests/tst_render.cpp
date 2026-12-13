// 渲染控件测试：显示模式、光照与 handler、拾取、光标世界坐标、
// 前后处理效果、键盘快捷键与按需渲染。
//
// 由 tst_features.cpp 按模块拆分而来：公共夹具见 FeatureTestBase.h，
// 事件注入与几何构造工具见 FeatureTestSupport.h。
#include "FeatureTestBase.h"
#include "render/MeasureMath.h"

#include <cmath>
#include <cstring>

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
    void preProcessRestoresSceneState();
    void viewerPickAndHover();
    void viewerKeyboardShortcuts();
    void onDemandRenderingStopsWhenIdle();
    void measureMathHelpers();
    void widgetStandardViewsAndOrtho();
    void widgetSectionAndMeasure();
    void widgetRenderToImage();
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

    // 回归：模型节点自带（或材质页旧版遗留）的 PolygonMode 不能锁死工具栏
    // 绘制模式。内容根上的 POLYGONMODE 必须带 OVERRIDE，否则子节点那份
    // 会盖住继承值，实体/线框/点切换就对这棵子树失效。
    cube->getOrCreateStateSet()->setAttributeAndModes(
        new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK, osg::PolygonMode::LINE),
        osg::StateAttribute::ON);
    h.widget.setDisplayMode(OSGWidget::Solid);
    {
        osg::StateSet* rootSS = h.widget.getSceneData()->getStateSet();
        QVERIFY2(rootSS != nullptr, "内容根没有 StateSet");
        const auto* pair = rootSS->getAttributePair(osg::StateAttribute::POLYGONMODE);
        QVERIFY2(pair != nullptr, "实体模式下内容根没有 PolygonMode");
        QVERIFY2(pair->second & osg::StateAttribute::OVERRIDE,
                 "绘制模式缺少 OVERRIDE，节点级 PolygonMode 会锁死工具栏切换");
        auto* pm = dynamic_cast<osg::PolygonMode*>(pair->first.get());
        QVERIFY2(pm != nullptr, "内容根的 PolygonMode 类型不正确");
        QCOMPARE(pm->getMode(osg::PolygonMode::FRONT_AND_BACK), osg::PolygonMode::FILL);
    }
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

// 回归：关掉特效后 StateSet 必须回到模型原始状态。历史上 detach 只
// removeAttribute(m_program)，且零特效时从不被调用，结果画面一直跑在
// 特效着色器的简化光照/纹理路径上，用户看到的就是“材质和纹理丢了”。
void RenderFeatureTest::preProcessRestoresSceneState()
{
    osg::ref_ptr<osg::Geode> geode = makeCubeGeode(false, true, true);
    osg::StateSet* ss = geode->getOrCreateStateSet();

    osg::ref_ptr<osg::Material> material = new osg::Material;
    material->setDiffuse(osg::Material::FRONT_AND_BACK, osg::Vec4(0.2f, 0.6f, 0.9f, 1.0f));
    ss->setAttributeAndModes(material.get(), osg::StateAttribute::ON);

    osg::ref_ptr<osg::Image> image = new osg::Image;
    image->allocateImage(2, 2, 1, GL_RGBA, GL_UNSIGNED_BYTE);
    memset(image->data(), 255, static_cast<size_t>(image->getTotalSizeInBytes()));
    osg::ref_ptr<osg::Texture2D> texture = new osg::Texture2D(image.get());
    ss->setTextureAttributeAndModes(0, texture.get(), osg::StateAttribute::ON);

    const size_t uniformCount = ss->getUniformList().size();

    osg::ref_ptr<osg::Group> root = new osg::Group;
    root->addChild(geode.get());

    PreProcessManager ppm;
    ppm.attach(root.get());
    QVERIFY(ppm.isAttached());
    QVERIFY2(ss->getAttribute(osg::StateAttribute::PROGRAM) != nullptr,
             "特效开启后 StateSet 没有接管渲染的着色器");
    QVERIFY(ss->getUniformList().size() > uniformCount);

    // 开一个再关掉，然后走 OSGWidget 零特效时同样的收尾路径
    ppm.setEffectEnabled(PreProcessManager::CelShading, true);
    ppm.setEffectEnabled(PreProcessManager::CelShading, false);
    QVERIFY(!ppm.hasEnabledEffects());
    ppm.detach();
    QVERIFY(!ppm.isAttached());

    QVERIFY2(ss->getAttribute(osg::StateAttribute::PROGRAM) == nullptr,
             "特效关闭后着色器仍挂在 StateSet 上（材质/纹理无法恢复）");
    QCOMPARE(ss->getUniformList().size(), uniformCount);
    QVERIFY2(ss->getAttribute(osg::StateAttribute::MATERIAL) == material.get(),
             "材质属性被特效改动了");
    QVERIFY2(ss->getTextureAttribute(0, osg::StateAttribute::TEXTURE) == texture.get(),
             "纹理属性被特效改动了");
    QCOMPARE(ss->getTextureMode(0, GL_TEXTURE_2D),
             osg::StateAttribute::GLModeValue(osg::StateAttribute::ON));

    // 模型自带着色器时必须装回原对象，而不是一删了之
    osg::ref_ptr<osg::Program> ownProgram = new osg::Program;
    ss->setAttributeAndModes(ownProgram.get(), osg::StateAttribute::ON);
    ppm.attach(root.get());
    QVERIFY2(ss->getAttribute(osg::StateAttribute::PROGRAM) != ownProgram.get(),
             "特效开启后应接管模型自带程序");
    ppm.detach();
    QCOMPARE(ss->getAttribute(osg::StateAttribute::PROGRAM),
             static_cast<osg::StateAttribute*>(ownProgram.get()));

    // 视图层：零特效时 ensurePreProcessInitialized 必须真的调 detach。
    // 历史上这里只 attach 不 detach，用户关掉特效后模型永远停在着色器状态。
    RenderHarness h;
    QVERIFY(h.ready());
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false);
    osg::StateSet* cubeSs = cube->getOrCreateStateSet();
    h.widget.setSceneData(cube.get());
    QTest::qWait(150);

    PreProcessManager* mgr = h.widget.preProcessManager();
    QVERIFY(mgr != nullptr);
    mgr->setEffectEnabled(PreProcessManager::PhongEnhanced, true);
    h.widget.ensurePreProcessInitialized();
    QVERIFY(mgr->isAttached());
    QVERIFY(cubeSs->getAttribute(osg::StateAttribute::PROGRAM) != nullptr);

    mgr->setEffectEnabled(PreProcessManager::PhongEnhanced, false);
    h.widget.ensurePreProcessInitialized();
    QVERIFY(!mgr->isAttached());
    QVERIFY2(cubeSs->getAttribute(osg::StateAttribute::PROGRAM) == nullptr,
             "关闭特效后视图层没有还原模型着色状态");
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

// 测量几何：距离 / 折线长度 / 角度 / 多边形面积与形心
void RenderFeatureTest::measureMathHelpers()
{
    const osg::Vec3d origin(0.0, 0.0, 0.0);
    const osg::Vec3d x3(3.0, 0.0, 0.0);
    const osg::Vec3d y4(0.0, 4.0, 0.0);

    QCOMPARE(MeasureMath::distance(origin, x3), 3.0);
    QCOMPARE(MeasureMath::distance(x3, x3), 0.0);

    // 折线长度 = 各段之和（3 + 4）
    const std::vector<osg::Vec3d> polyline{ origin, x3, x3 + y4 };
    QCOMPARE(MeasureMath::polylineLength(polyline), 7.0);
    QCOMPARE(MeasureMath::polylineLength(std::vector<osg::Vec3d>{ x3 }), 0.0);

    // 直角 90°、反向 180°、退化边长返回 0
    QVERIFY(std::fabs(MeasureMath::angleDegrees(x3, origin, y4) - 90.0) < 1e-9);
    QVERIFY(std::fabs(MeasureMath::angleDegrees(x3, origin, osg::Vec3d(-3.0, 0.0, 0.0)) - 180.0) < 1e-9);
    QCOMPARE(MeasureMath::angleDegrees(origin, origin, x3), 0.0);

    // 2x2 正方形：面积 4，形心在中心；顶点顺序反转后面积不变
    const std::vector<osg::Vec3d> square{
        osg::Vec3d(0, 0, 0), osg::Vec3d(2, 0, 0), osg::Vec3d(2, 2, 0), osg::Vec3d(0, 2, 0) };
    QVERIFY(std::fabs(MeasureMath::polygonArea(square) - 4.0) < 1e-9);
    QVERIFY((MeasureMath::polygonCentroid(square) - osg::Vec3d(1, 1, 0)).length() < 1e-9);

    const std::vector<osg::Vec3d> reversed(square.rbegin(), square.rend());
    QVERIFY(std::fabs(MeasureMath::polygonArea(reversed) - 4.0) < 1e-9);
}

// 标准视图 + 正交投影：切换后仍能看到模型像素
void RenderFeatureTest::widgetStandardViewsAndOrtho()
{
    RenderHarness h;
    QVERIFY(h.ready());
    QTest::qWait(200);

    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false);
    h.widget.setSceneData(cube.get());
    QTest::qWait(150);

    // 包围盒应覆盖 ±1 的立方体，中心在原点
    const osg::BoundingBox bb = h.widget.sceneBounds();
    QVERIFY(bb.valid());
    QVERIFY(std::fabs(bb.center().x()) < 1e-6);
    QVERIFY(std::fabs(bb.radius() - std::sqrt(3.0)) < 1e-4);

    const QRgb bg = qRgb(51, 51, 64);   // 默认清屏色
    const OSGWidget::StandardView views[] = {
        OSGWidget::FrontView, OSGWidget::BackView, OSGWidget::LeftView,
        OSGWidget::RightView, OSGWidget::TopView, OSGWidget::BottomView,
        OSGWidget::IsometricView };
    for (OSGWidget::StandardView view : views)
    {
        h.widget.setStandardView(view);
        QTest::qWait(120);
        const QImage img = h.widget.grabFramebuffer();
        QVERIFY2(!img.isNull(), "标准视图切换后无法渲染");
        QVERIFY2(nonBackgroundPixels(img, bg) > 200, "标准视图下看不到模型像素");
    }

    // 正交投影：开关状态可见，投影切换后仍能看到模型
    QVERIFY(!h.widget.isOrthographicProjection());
    h.widget.setOrthographicProjection(true);
    QVERIFY(h.widget.isOrthographicProjection());
    h.widget.setStandardView(OSGWidget::FrontView);
    QTest::qWait(150);
    QVERIFY2(nonBackgroundPixels(h.widget.grabFramebuffer(), bg) > 200,
             "正交投影下看不到模型像素");

    // 正交下重新取景与普通投影切换都不应破坏渲染
    h.widget.fitToView();
    QTest::qWait(150);
    QVERIFY(!h.widget.grabFramebuffer().isNull());

    h.widget.setOrthographicProjection(false);
    QVERIFY(!h.widget.isOrthographicProjection());
    QTest::qWait(120);
    QVERIFY(nonBackgroundPixels(h.widget.grabFramebuffer(), bg) > 200);
}

// 剖切面与测量：状态推演 + 渲染不崩溃
void RenderFeatureTest::widgetSectionAndMeasure()
{
    RenderHarness h;
    QVERIFY(h.ready());
    QTest::qWait(200);

    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false);
    h.widget.setSceneData(cube.get());
    h.widget.setStandardView(OSGWidget::FrontView);
    QTest::qWait(150);

    // 剖切位置沿轴线性变化（±1 立方体：0.5 → 0，0 → -1）
    double value = 0.0;
    h.widget.setSectionAxis(OSGWidget::SectionX);
    h.widget.setSectionOffset(0.5);
    QVERIFY(h.widget.sectionPlanePosition(&value));
    QVERIFY(std::fabs(value) < 1e-6);
    h.widget.setSectionOffset(0.0);
    QVERIFY(h.widget.sectionPlanePosition(&value));
    QVERIFY(std::fabs(value + 1.0) < 1e-6);

    h.widget.setSectionEnabled(true);
    QVERIFY(h.widget.isSectionEnabled());
    QTest::qWait(150);
    QVERIFY2(!h.widget.grabFramebuffer().isNull(), "剖切开启后无法渲染");

    h.widget.setSectionFlipped(true);
    QTest::qWait(120);
    QVERIFY2(!h.widget.grabFramebuffer().isNull(), "剖切翻转后无法渲染");

    h.widget.setSectionEnabled(false);
    h.widget.setSectionFlipped(false);
    QTest::qWait(120);
    QVERIFY(!h.widget.grabFramebuffer().isNull());

    // 测量：两次左键得到一段距离，且不触发节点拾取
    QSignalSpy pickSpy(&h.widget, &OSGWidget::nodeClicked);
    h.widget.setMeasureMode(OSGWidget::MeasureDistance);
    QCOMPARE(h.widget.measureMode(), OSGWidget::MeasureDistance);
    sendMouseClick(&h.widget, QPoint(240, 180));
    sendMouseClick(&h.widget, QPoint(280, 200));
    QTest::qWait(150);
    QCOMPARE(pickSpy.count(), 0);
    QCOMPARE(h.widget.measureItemCount(), 1);
    QVERIFY2(!h.widget.grabFramebuffer().isNull(), "测量点击后视图无法渲染");

    // 只落一个点的半成品：Esc 退出时必须丢弃，不留半截标注
    sendMouseClick(&h.widget, QPoint(260, 220));
    QCOMPARE(h.widget.measureItemCount(), 2);
    QSignalSpy exitSpy(&h.widget, &OSGWidget::exitRequested);
    sendKey(&h.widget, Qt::Key_Escape, QString(QChar(0x1b)));
    QCOMPARE(h.widget.measureMode(), OSGWidget::NoMeasure);
    QCOMPARE(exitSpy.count(), 0);
    QCOMPARE(h.widget.measureItemCount(), 1);   // 已完成的一段保留，半成品被丢弃

    // Esc 退出后叠加层隐藏，不应再影响 GL 画面
    QTest::qWait(150);
    QVERIFY2(!h.widget.grabFramebuffer().isNull(), "退出测量后视图无法渲染");

    h.widget.clearMeasurements();
    QCOMPARE(h.widget.measureItemCount(), 0);
}

// 离屏出图：尺寸、格式与像素内容
void RenderFeatureTest::widgetRenderToImage()
{
    RenderHarness h;
    QVERIFY(h.ready());
    QTest::qWait(200);

    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false);
    h.widget.setSceneData(cube.get());
    h.widget.setStandardView(OSGWidget::FrontView);
    QTest::qWait(150);

    osg::Image* raw = nullptr;
    // 用与默认视口一致的清屏色：模型受光后接近纯白，白底无法区分“没画出东西”
    const osg::Vec4 bgColor(0.2f, 0.2f, 0.25f, 1.0f);
    QVERIFY(h.widget.renderToImage(160, 120, bgColor, &raw));
    osg::ref_ptr<osg::Image> image = raw;
    QVERIFY(image.valid());
    QCOMPARE(image->s(), 160);
    QCOMPARE(image->t(), 120);
    QCOMPARE(image->getPixelFormat(), GL_RGBA);

    // 出图里应当有与背景不同的模型像素
    const QImage view(image->data(), image->s(), image->t(),
                      image->getRowSizeInBytes(), QImage::Format_RGBA8888);
    QVERIFY2(nonBackgroundPixels(view, qRgb(51, 51, 64)) > 50, "出图结果里看不到模型像素");

    // 出图不应破坏窗口后续帧
    QTest::qWait(120);
    QVERIFY(!h.widget.grabFramebuffer().isNull());
}

int main(int argc, char** argv)
{
    return runFeatureTests<RenderFeatureTest>(argc, argv);
}

#include "tst_render.moc"

