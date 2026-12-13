// 节点编辑面板测试：网格修复、UV/贴图、页签门控、变换预览与提交、
// 材质作用域写时复制、撤销命令与场景控制项。
//
// 由 tst_features.cpp 按模块拆分而来：公共夹具见 FeatureTestBase.h，
// 事件注入与几何构造工具见 FeatureTestSupport.h。
#include "FeatureTestBase.h"

#include <QIcon>
#include <QMenu>

#include <memory>

class NodeEditorFeatureTest : public FeatureTestBase
{
    Q_OBJECT

private slots:
    void initTestCase() { initFixture(); }
    void cleanupTestCase() { cleanupFixture(); }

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
    void sceneTreeVisibilityToggle();
    void sceneTreeExpandColumnAndContextMenu();
    void nodeEditorTransformAndSceneControls();
};

void NodeEditorFeatureTest::nodeEditorMeshOps()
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

        // 12 面立方体没有能安全折叠的边（旧实现会把它塌成 5 个顶点 / 6 个面，
        // 表现为“面都是乱的”），简化必须保形而不是硬减面。
        const unsigned trianglesAfter = countTriangles(dock.getCurrentNode());
        QVERIFY2(trianglesAfter <= trianglesBefore, qPrintable(
            QStringLiteral("简化后三角形数 %1 超过简化前 %2")
                .arg(trianglesAfter).arg(trianglesBefore)));
        QVERIFY2(trianglesAfter >= 10u, qPrintable(
            QStringLiteral("立方体被塌陷：三角形数 %1").arg(trianglesAfter)));

        stack.undo();
        QVERIFY(countTriangles(dock.getCurrentNode()) >= trianglesBefore);
        ratioSpin->setValue(100);
    }

    // 关闭面板时不应崩溃
    dock.setNode(nullptr);
    QVERIFY(dock.getCurrentNode() == nullptr);
}

void NodeEditorFeatureTest::nodeEditorTextureUv()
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

// A1：编辑目标门控 —— 未显式选中节点时节点级页内容置灰，选中后恢复启用；
// 页签停在哪由用户手动决定，清空选中/切换节点都不能自动把面板弹回场景页。
void NodeEditorFeatureTest::nodeEditorTabGating()
{
    QUndoStack stack;
    OSGWidget widget;
    NodeEditorDock dock(&widget, &stack);

    QTabWidget* tabs = dock.findChild<QTabWidget*>();
    QLabel* targetLabel = dock.findChild<QLabel*>(QStringLiteral("lblEditTarget"));
    QVERIFY(tabs && targetLabel);
    QCOMPARE(tabs->count(), 5);

    // 构造：节点级页内容置灰，初始默认停在场景页
    for (int i = 0; i < 4; ++i)
        QVERIFY2(!tabs->widget(i)->isEnabled(), qPrintable(QStringLiteral("页 %1 应置灰").arg(i)));
    QVERIFY(tabs->widget(4)->isEnabled());
    QCOMPARE(tabs->currentIndex(), 4);
    QVERIFY(targetLabel->text().isEmpty());

    // 有场景但未选中：提示选择节点，页内容仍置灰
    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(true);
    root->addChild(cube.get());
    widget.setSceneData(root.get());
    dock.syncFromNode();
    QVERIFY(!tabs->widget(0)->isEnabled());
    QCOMPARE(tabs->currentIndex(), 4);
    QVERIFY2(!targetLabel->text().isEmpty(), "未选中时应显示选择提示");

    // 选中节点：页内容启用，目标标签显示编辑对象（类名与语言无关）
    dock.setNode(cube.get());
    for (int i = 0; i < 4; ++i)
        QVERIFY2(tabs->widget(i)->isEnabled(), qPrintable(QStringLiteral("页 %1 应启用").arg(i)));
    QVERIFY2(targetLabel->text().contains(QString::fromLatin1(cube->className())),
             qPrintable(QStringLiteral("目标标签文本: %1").arg(targetLabel->text())));

    // 回归：手动停在 Material 页编辑材质，点到空白处取消选中后仍应停在 Material
    tabs->setCurrentIndex(1);
    dock.setNode(nullptr);
    QCOMPARE(tabs->currentIndex(), 1);
    QVERIFY2(!tabs->widget(1)->isEnabled(), "未选中时材质页内容应置灰");
    QVERIFY(tabs->isTabEnabled(1));   // 页签本身仍可点，不靠禁用页签防误操作

    // 再次选中节点也不应换页
    dock.setNode(cube.get());
    QCOMPARE(tabs->currentIndex(), 1);
    QVERIFY(tabs->widget(1)->isEnabled());
}

// B1/A4：变换实时预览 + 防抖合并提交 + no-op 抑制 + 自动包裹宏命令撤销。
void NodeEditorFeatureTest::nodeEditorTransformPreviewCommit()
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
void NodeEditorFeatureTest::nodeEditorMaterialScopeCow()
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
void NodeEditorFeatureTest::nodeEditorMaterialNoSideEffects()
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
void NodeEditorFeatureTest::nodeEditorSceneTreeStateRestore()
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

// B3：法线重建折痕角阈值 —— 180° 全平滑，0° 保留硬边（顶点数更多），
// 默认 60°（90° 硬边保留，不会把机械件阴影抹成一片）。
void NodeEditorFeatureTest::nodeEditorCreaseAngle()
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
    QCOMPARE(creaseSpin->value(), 60.0);

    // 180°：焊接重合顶点后全平滑
    unsigned smoothVerts = 0;
    {
        creaseSpin->setValue(180.0);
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

void NodeEditorFeatureTest::editCommands()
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
void NodeEditorFeatureTest::nodeEditorMaterialRenderOptions()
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

    // --- 多边形模式：驱动视图绘制模式，而不是写节点 StateSet ---
    // 回归：曾经把 PolygonMode（无 OVERRIDE）写到节点上，它会盖住视图根上的
    // 绘制模式，表现就是编辑过材质后工具栏的实体/线框切换全部失效。
    pick(polyMode, 1); // 1 = Wireframe (LINE)
    flush();
    QVERIFY2(widget.displayMode() == OSGWidget::Wireframe,
             "材质页选择线框后没有切换视图绘制模式");
    QVERIFY2(!cube->getStateSet() ||
                 cube->getStateSet()->getAttribute(osg::StateAttribute::POLYGONMODE) == nullptr,
             "材质页不应把 PolygonMode 写到节点上（会锁死工具栏绘制模式）");

    // 反向同步：工具栏菜单 / W 键切换后，材质页下拉框跟随刷新
    widget.setDisplayMode(OSGWidget::Solid);
    QCOMPARE(polyMode->currentData().toInt(), static_cast<int>(osg::PolygonMode::FILL));
    widget.setDisplayMode(OSGWidget::Points);
    QCOMPARE(polyMode->currentData().toInt(), static_cast<int>(osg::PolygonMode::POINT));
    widget.setDisplayMode(OSGWidget::Solid);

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
void NodeEditorFeatureTest::nodeEditorTextureRemoveWrap()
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
void NodeEditorFeatureTest::nodeEditorTextureOverridesSubtree()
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
void NodeEditorFeatureTest::sceneTreeHeaderFillsWidth()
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
        // 可见性（小眼睛）列：固定窄列，放图标点即可
        QCOMPARE(view->model()->columnCount(), 4);
        QVERIFY2(h->sectionResizeMode(SceneTreeDock::kVisibilityColumn) == QHeaderView::Fixed,
                 qPrintable(QStringLiteral("%1：小眼睛列不是 Fixed（mode=%2）")
                                .arg(QString::fromUtf8(stage))
                                .arg(int(h->sectionResizeMode(SceneTreeDock::kVisibilityColumn)))));
        QVERIFY2(h->sectionSize(SceneTreeDock::kVisibilityColumn) == 26,
                 qPrintable(QStringLiteral("%1：小眼睛列宽度=%2（期望 26）")
                                .arg(QString::fromUtf8(stage))
                                .arg(h->sectionSize(SceneTreeDock::kVisibilityColumn))));
        // 展开/折叠列：同为固定窄列
        QVERIFY2(h->sectionResizeMode(SceneTreeDock::kExpandColumn) == QHeaderView::Fixed,
                 qPrintable(QStringLiteral("%1：展开列不是 Fixed（mode=%2）")
                                .arg(QString::fromUtf8(stage))
                                .arg(int(h->sectionResizeMode(SceneTreeDock::kExpandColumn)))));
        QVERIFY2(h->sectionSize(SceneTreeDock::kExpandColumn) == 26,
                 qPrintable(QStringLiteral("%1：展开列宽度=%2（期望 26）")
                                .arg(QString::fromUtf8(stage))
                                .arg(h->sectionSize(SceneTreeDock::kExpandColumn))));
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

// 场景树小眼睛：点可见性列只发出切换请求（本身不改 NodeMask，交给撤销栈），
// 命令提交后重建树，图标与名称颜色随可见性变化；父节点隐藏时子节点一并
// 视为隐藏，点子节点会带出需要一并打开的隐藏祖先。
void NodeEditorFeatureTest::sceneTreeVisibilityToggle()
{
    SceneTreeDock dock;
    auto* view = dock.findChild<QTreeView*>();
    QVERIFY(view != nullptr);
    QCOMPARE(view->model()->columnCount(), 4);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Group> group = new osg::Group;
    group->setName("group");
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false);
    cube->setName("cube");
    group->addChild(cube.get());
    root->addChild(group.get());
    dock.updateTree(root.get());

    std::function<QModelIndex(const QModelIndex&, osg::Node*)> findRow =
        [&](const QModelIndex& parent, osg::Node* target) -> QModelIndex {
        const QAbstractItemModel* model = view->model();
        for (int r = 0; r < model->rowCount(parent); ++r)
        {
            const QModelIndex idx = model->index(r, SceneTreeDock::kNodeColumn, parent);
            if (idx.data(Qt::UserRole).value<quintptr>() == reinterpret_cast<quintptr>(target))
                return idx;
            const QModelIndex sub = findRow(idx, target);
            if (sub.isValid()) return sub;
        }
        return {};
    };
    auto eyeIndex = [&](osg::Node* node) -> QModelIndex {
        const QModelIndex nameIdx = findRow(QModelIndex(), node);
        if (!nameIdx.isValid()) return {};
        return view->model()->index(nameIdx.row(), SceneTreeDock::kVisibilityColumn,
                                    nameIdx.parent());
    };

    const QModelIndex eye = eyeIndex(cube.get());
    QVERIFY2(eye.isValid(), "未找到节点的小眼睛单元格");
    const QIcon shownIcon = eye.data(Qt::DecorationRole).value<QIcon>();
    QVERIFY2(!shownIcon.isNull(), "可见节点的小眼睛图标缺失");

    osg::Node* toggledNode = nullptr;
    bool toggledVisible = true;
    QList<osg::Node*> toggledAncestors;
    int toggleCount = 0;
    QObject::connect(&dock, &SceneTreeDock::nodeVisibilityToggled,
                     [&](osg::Node* n, bool v, const QList<osg::Node*>& ancestors) {
        toggledNode = n;
        toggledVisible = v;
        toggledAncestors = ancestors;
        ++toggleCount;
    });

    // 可见节点 → 请求隐藏（visible=false），且树内不直接改 NodeMask
    QMetaObject::invokeMethod(view, "clicked", Qt::DirectConnection, Q_ARG(QModelIndex, eye));
    QCOMPARE(toggleCount, 1);
    QCOMPARE(toggledNode, static_cast<osg::Node*>(cube.get()));
    QVERIFY2(!toggledVisible, "可见节点点击眼睛应请求隐藏");
    QVERIFY2(cube->getNodeMask() != 0, "场景树不应直接修改 NodeMask（可见性需经撤销栈）");

    // 隐藏后重建：图标换掉、名称置灰，但眼睛仍可点（自身状态可恢复）
    VisibilityCommand hide(cube.get(), false);
    hide.redo();
    dock.updateTree(root.get());
    const QModelIndex hiddenEye = eyeIndex(cube.get());
    QVERIFY2(hiddenEye.isValid(), "隐藏后未找到小眼睛单元格");
    QCOMPARE(hiddenEye.data(SceneTreeDock::kVisibilityStateRole).toInt(),
             static_cast<int>(SceneTreeDock::VisibilityState::HiddenSelf));
    QVERIFY2(hiddenEye.data(Qt::DecorationRole).value<QIcon>().cacheKey() != shownIcon.cacheKey(),
             "隐藏后小眼睛图标未切换");
    QVERIFY2((hiddenEye.flags() & Qt::ItemIsEnabled) != 0,
             "自身隐藏的节点仍应可点眼睛恢复");
    QVERIFY2(hiddenEye.siblingAtColumn(SceneTreeDock::kNodeColumn)
                 .data(Qt::ForegroundRole).isValid(),
             "隐藏节点名称未置灰");

    // 隐藏节点 → 请求显示（visible=true），无隐藏祖先
    QMetaObject::invokeMethod(view, "clicked", Qt::DirectConnection,
                              Q_ARG(QModelIndex, hiddenEye));
    QCOMPARE(toggleCount, 2);
    QVERIFY2(toggledVisible, "隐藏节点点击眼睛应请求显示");
    QVERIFY2(toggledAncestors.isEmpty(), "自身隐藏时不应要求打开祖先");

    // 撤销恢复可见，图标回到睁眼
    hide.undo();
    dock.updateTree(root.get());
    QCOMPARE(eyeIndex(cube.get()).data(Qt::DecorationRole).value<QIcon>().cacheKey(),
             shownIcon.cacheKey());

    // 父节点隐藏：子节点一并视为隐藏（灰色睁眼），但子节点自身 NodeMask 不改
    VisibilityCommand hideGroup(group.get(), false);
    hideGroup.redo();
    dock.updateTree(root.get());
    const QModelIndex childEye = eyeIndex(cube.get());
    QVERIFY2(childEye.isValid(), "父节点隐藏后未找到子节点的小眼睛单元格");
    QCOMPARE(childEye.data(SceneTreeDock::kVisibilityStateRole).toInt(),
             static_cast<int>(SceneTreeDock::VisibilityState::HiddenByAncestor));
    QVERIFY2((childEye.flags() & Qt::ItemIsEnabled) != 0,
             "被父级遮住的子节点仍应可点（点击会一并显示祖先）");
    QVERIFY2(childEye.data(Qt::DecorationRole).value<QIcon>().cacheKey() != shownIcon.cacheKey(),
             "被父级遮住时小眼睛未切换成灰色版本");
    QVERIFY2(childEye.siblingAtColumn(SceneTreeDock::kNodeColumn)
                 .data(Qt::ForegroundRole).isValid(),
             "父节点隐藏时子节点名称未置灰");
    QVERIFY2(cube->getNodeMask() != 0, "父节点隐藏不应改写子节点的 NodeMask");

    // 点子节点：带出需要一并打开的隐藏祖先（自顶向下），自身已可见不需再改
    const int countBefore = toggleCount;
    QMetaObject::invokeMethod(view, "clicked", Qt::DirectConnection,
                              Q_ARG(QModelIndex, childEye));
    QCOMPARE(toggleCount, countBefore + 1);
    QCOMPARE(toggledNode, static_cast<osg::Node*>(cube.get()));
    QVERIFY2(toggledVisible, "被父级遮住的子节点点击眼睛应请求显示");
    QCOMPARE(toggledAncestors.size(), 1);
    QCOMPARE(toggledAncestors.first(), static_cast<osg::Node*>(group.get()));

    // 按 MainWindow 的方式打开祖先（单条命令）后，子节点回到可见
    VisibilityCommand showGroup(group.get(), true);
    showGroup.redo();
    dock.updateTree(root.get());
    const QModelIndex shownChildEye = eyeIndex(cube.get());
    QCOMPARE(shownChildEye.data(SceneTreeDock::kVisibilityStateRole).toInt(),
             static_cast<int>(SceneTreeDock::VisibilityState::Visible));
    QCOMPARE(shownChildEye.data(Qt::DecorationRole).value<QIcon>().cacheKey(),
             shownIcon.cacheKey());

    // 撤销祖先的显示 → 子节点重新回到被父级遮住的状态
    showGroup.undo();
    dock.updateTree(root.get());
    const QModelIndex restoredEye = eyeIndex(cube.get());
    QVERIFY2(restoredEye.isValid(), "恢复父节点后未找到子节点的小眼睛单元格");
    QCOMPARE(restoredEye.data(SceneTreeDock::kVisibilityStateRole).toInt(),
             static_cast<int>(SceneTreeDock::VisibilityState::HiddenByAncestor));
}

namespace
{
// 按 OSG 节点指针在场景树模型里定位名称列索引（列号统一用常量，不硬编码）
QModelIndex findSceneTreeRow(const QAbstractItemModel* model, osg::Node* target,
                             const QModelIndex& parent = QModelIndex())
{
    for (int r = 0; r < model->rowCount(parent); ++r)
    {
        const QModelIndex idx = model->index(r, SceneTreeDock::kNodeColumn, parent);
        if (idx.data(Qt::UserRole).value<quintptr>() == reinterpret_cast<quintptr>(target))
            return idx;
        const QModelIndex sub = findSceneTreeRow(model, target, idx);
        if (sub.isValid()) return sub;
    }
    return {};
}

QModelIndex sceneTreeCell(const QAbstractItemModel* model, osg::Node* node, int column)
{
    const QModelIndex row = findSceneTreeRow(model, node);
    if (!row.isValid()) return {};
    return model->index(row.row(), column, row.parent());
}
} // namespace

// 场景树展开/折叠列与行右键菜单：点箭头切换展开并刷新图标，叶子行无箭头；
// 右键菜单提供 显示/隐藏 与 展开/折叠，动作触发即生效（可见性仍只发请求，
// 不进 NodeMask 直改，保证走撤销栈）。
void NodeEditorFeatureTest::sceneTreeExpandColumnAndContextMenu()
{
    SceneTreeDock dock;
    auto* view = dock.findChild<QTreeView*>();
    QVERIFY(view != nullptr);
    QCOMPARE(view->model()->columnCount(), 4);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Group> group = new osg::Group;
    group->setName("group");
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false);
    cube->setName("cube");
    group->addChild(cube.get());
    root->addChild(group.get());
    dock.updateTree(root.get());

    QVERIFY2(findSceneTreeRow(view->model(), group.get()).isValid(), "未定位到分组节点行");
    QVERIFY2(findSceneTreeRow(view->model(), cube.get()).isValid(), "未定位到叶子节点行");

    // 首次加载默认展开三层，先显式折叠分组，从折叠态开始验证
    view->collapse(findSceneTreeRow(view->model(), group.get()));
    QVERIFY(!view->isExpanded(findSceneTreeRow(view->model(), group.get())));

    // 分组行有展开箭头，叶子行留空
    const QIcon foldedIcon =
        sceneTreeCell(view->model(), group.get(), SceneTreeDock::kExpandColumn)
            .data(Qt::DecorationRole).value<QIcon>();
    QVERIFY2(!foldedIcon.isNull(), "分组节点的展开箭头图标缺失");
    const QIcon leafIcon =
        sceneTreeCell(view->model(), cube.get(), SceneTreeDock::kExpandColumn)
            .data(Qt::DecorationRole).value<QIcon>();
    QVERIFY2(leafIcon.isNull(), "叶子节点不应有展开箭头");

    // 展开列：首次点击展开，图标切换成下向箭头
    QMetaObject::invokeMethod(view, "clicked", Qt::DirectConnection,
                              Q_ARG(QModelIndex,
                                    sceneTreeCell(view->model(), group.get(), SceneTreeDock::kExpandColumn)));
    QVERIFY2(view->isExpanded(findSceneTreeRow(view->model(), group.get())),
             "点展开列未展开分组节点");
    const QIcon expandedIcon =
        sceneTreeCell(view->model(), group.get(), SceneTreeDock::kExpandColumn)
            .data(Qt::DecorationRole).value<QIcon>();
    QVERIFY2(expandedIcon.cacheKey() != foldedIcon.cacheKey(), "展开后箭头图标未切换");

    // 再次点击折叠，图标回到右向箭头
    QMetaObject::invokeMethod(view, "clicked", Qt::DirectConnection,
                              Q_ARG(QModelIndex,
                                    sceneTreeCell(view->model(), group.get(), SceneTreeDock::kExpandColumn)));
    QVERIFY2(!view->isExpanded(findSceneTreeRow(view->model(), group.get())),
             "再次点展开列未折叠分组节点");
    QCOMPARE(sceneTreeCell(view->model(), group.get(), SceneTreeDock::kExpandColumn)
                 .data(Qt::DecorationRole).value<QIcon>().cacheKey(),
             foldedIcon.cacheKey());

    // 叶子行点箭头无效果：叶子没有子项，展开状态不应发生变化
    // （expandToDepth 会给无子项行的 expanded 标志位留下痕迹，
    //   所以这里比对点击前后而不是断言 false）
    const bool leafExpandedBefore =
        view->isExpanded(findSceneTreeRow(view->model(), cube.get()));
    QMetaObject::invokeMethod(view, "clicked", Qt::DirectConnection,
                              Q_ARG(QModelIndex,
                                    sceneTreeCell(view->model(), cube.get(), SceneTreeDock::kExpandColumn)));
    QCOMPARE(view->isExpanded(findSceneTreeRow(view->model(), cube.get())),
             leafExpandedBefore);
    QVERIFY2(sceneTreeCell(view->model(), cube.get(), SceneTreeDock::kExpandColumn)
                 .data(Qt::DecorationRole).value<QIcon>().isNull(),
             "叶子节点点击后仍不应出现展开箭头");

    // --- 右键菜单：可见节点 → 隐藏 + 展开 ---
    int toggleCount = 0;
    bool toggledVisible = true;
    QList<osg::Node*> toggledAncestors;
    QObject::connect(&dock, &SceneTreeDock::nodeVisibilityToggled,
                     [&](osg::Node* /*node*/, bool visible,
                         const QList<osg::Node*>& ancestors) {
        toggledVisible = visible;
        toggledAncestors = ancestors;
        ++toggleCount;
    });

    {
        std::unique_ptr<QMenu> menu(
            dock.createContextMenu(findSceneTreeRow(view->model(), group.get())));
        QVERIFY2(menu != nullptr, "右键菜单构建失败");
        QCOMPARE(menu->actions().size(), 2);
        QCOMPARE(menu->actions().at(0)->text(), SceneTreeDock::tr("Hide Node"));
        QCOMPARE(menu->actions().at(1)->text(), SceneTreeDock::tr("Expand"));
        QVERIFY2(menu->actions().at(1)->isEnabled(), "分组节点的展开项应可用");

        // 展开项触发即展开（纯 view 操作，不产生撤销记录）
        menu->actions().at(1)->trigger();
        QVERIFY2(view->isExpanded(findSceneTreeRow(view->model(), group.get())),
                 "右键菜单的展开项未生效");
        QCOMPARE(toggleCount, 0);

        // 隐藏项只发请求，不直接改 NodeMask
        menu->actions().at(0)->trigger();
        QCOMPARE(toggleCount, 1);
        QVERIFY2(!toggledVisible, "右键菜单的隐藏项未请求隐藏");
        QVERIFY2(group->getNodeMask() != 0, "右键菜单不应直接修改 NodeMask（需经撤销栈）");
    }

    // 展开后再建菜单，文本变为“折叠”
    {
        std::unique_ptr<QMenu> menu(
            dock.createContextMenu(findSceneTreeRow(view->model(), group.get())));
        QVERIFY(menu != nullptr);
        QCOMPARE(menu->actions().at(1)->text(), SceneTreeDock::tr("Collapse"));
    }

    // 叶子行菜单：展开项置灰
    {
        std::unique_ptr<QMenu> leafMenu(
            dock.createContextMenu(findSceneTreeRow(view->model(), cube.get())));
        QVERIFY(leafMenu != nullptr);
        QCOMPARE(leafMenu->actions().size(), 2);
        QVERIFY2(!leafMenu->actions().at(1)->isEnabled(), "叶子节点的展开项应置灰");
    }

    // --- 父节点隐藏后：子节点菜单变成“显示”，触发时带上隐藏祖先 ---
    VisibilityCommand hideGroup(group.get(), false);
    hideGroup.redo();
    dock.updateTree(root.get());
    {
        std::unique_ptr<QMenu> childMenu(
            dock.createContextMenu(findSceneTreeRow(view->model(), cube.get())));
        QVERIFY(childMenu != nullptr);
        QCOMPARE(childMenu->actions().at(0)->text(), SceneTreeDock::tr("Show Node"));

        const int before = toggleCount;
        childMenu->actions().at(0)->trigger();
        QCOMPARE(toggleCount, before + 1);
        QVERIFY2(toggledVisible, "被父级遮住的子节点右键应请求显示");
        QCOMPARE(toggledAncestors.size(), 1);
        QCOMPARE(toggledAncestors.first(), static_cast<osg::Node*>(group.get()));
    }
    hideGroup.undo();
    dock.updateTree(root.get());
}

// A6：变换等比缩放/重置，以及场景页的光照与背景控制是否接线到渲染控件。
void NodeEditorFeatureTest::nodeEditorTransformAndSceneControls()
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

int main(int argc, char** argv)
{
    return runFeatureTests<NodeEditorFeatureTest>(argc, argv);
}

#include "tst_nodeeditor.moc"

