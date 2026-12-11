#include "ui/NodeEditorDock.h"
#include "ui/editor/MaterialPage.h"
#include "ui/editor/MeshPage.h"
#include "ui/editor/NodeEditorContext.h"
#include "ui/editor/SceneOptionsPage.h"
#include "ui/editor/TexturePage.h"
#include "ui/editor/TransformPage.h"
#include "render/OSGWidget.h"

#include <QEvent>
#include <QLabel>
#include <QScrollArea>
#include <QTabWidget>
#include <QUndoStack>
#include <QVBoxLayout>

#include <osg/MatrixTransform>

// NodeEditorDock 主实现：构造、页签骨架与节点绑定。
// 各页签的具体编辑逻辑已拆到 ui/editor/*Page，这里只负责：
//   - 持有唯一的"当前编辑目标"（显式选中节点 / 场景根回退）
//   - 把上下文回调注入页签
//   - 撤销/重做后校正编辑目标
//   - 语言切换时重建页签

// ============================================================================
// Construction
// ============================================================================

NodeEditorDock::NodeEditorDock(OSGWidget* osgWidget, QUndoStack* undoStack, QWidget* parent)
    : QDockWidget(tr("Node Editor"), parent)
{
    m_ctx = std::make_unique<NodeEditorContext>();
    m_ctx->view = osgWidget;
    m_ctx->undo = undoStack;
    m_ctx->effectiveNode = [this]() { return effectiveNode(); };
    m_ctx->hasTarget = [this]() { return m_currentNode.valid(); };
    m_ctx->notifyEdited = [this](osg::Node* node) { emit nodeEdited(node); };
    m_ctx->setCurrentNode = [this](osg::Node* node) { m_currentNode = node; };
    m_ctx->setWrapUndoTarget = [this](osg::Node* node) { m_wrapUndoTarget = node; };
    m_ctx->syncTransformPage = [this]() {
        if (m_transformPage) m_transformPage->sync();
    };

    setupUI();

    // 撤销/重做可能重建场景结构，需要重新校验编辑目标是否仍在场景中
    if (m_ctx->undo)
        connect(m_ctx->undo, &QUndoStack::indexChanged, this,
                &NodeEditorDock::resyncNodeAfterUndo);

    // 构造即执行一次门控：未选中节点时节点级页签禁用并停在场景页，
    // 避免启动初期（尚未加载模型）页签可点但内容无效
    syncFromNode();
}

// 各页内控件较多（材质、纹理、网格工具），直接放进 QTabWidget 会把整块
// 布局的最小高度抬到 900px 以上，进而把主窗口撑出屏幕；这里统一套一层
// 滚动区域，让 Dock 的最小高度保持很小。
static QWidget* scrollWrap(QWidget* page)
{
    QScrollArea* area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    area->setWidget(page);
    return area;
}

void NodeEditorDock::setupUI()
{
    m_tabWidget = new QTabWidget(this);
    rebuildTabs();

    // 编辑目标标签置于页签上方：始终显示当前编辑对象，避免"未选中时
    // 误操作整个场景"的隐患
    QWidget* container = new QWidget(this);
    QVBoxLayout* containerLayout = new QVBoxLayout(container);
    containerLayout->setContentsMargins(2, 2, 2, 2);
    containerLayout->setSpacing(2);
    m_targetLabel = new QLabel(container);
    m_targetLabel->setObjectName(QStringLiteral("lblEditTarget"));
    m_targetLabel->setWordWrap(true);
    m_targetLabel->setStyleSheet("font-weight: bold;");
    containerLayout->addWidget(m_targetLabel);
    containerLayout->addWidget(m_tabWidget, 1);
    setWidget(container);

    setMinimumWidth(280);
}

void NodeEditorDock::rebuildTabs()
{
    if (!m_tabWidget)
        return;

    // 页签标题与页内文本都是构建时写入的 tr() 结果，语言切换时只能重建。
    // 注意：QTabWidget::clear() 不会删除页，必须显式 delete，否则旧页会残留
    // 在 Qt 对象树上（findChild 会先找到旧页，且白白占内存）。
    while (m_tabWidget->count() > 0)
    {
        QWidget* page = m_tabWidget->widget(0);
        m_tabWidget->removeTab(0);
        delete page;
    }

    m_transformPage = nullptr;
    m_materialPage = nullptr;
    m_texturePage = nullptr;
    m_meshPage = nullptr;
    m_scenePage = nullptr;

    m_transformPage = new TransformPage(m_ctx.get());
    m_materialPage = new MaterialPage(m_ctx.get());
    m_texturePage = new TexturePage(m_ctx.get());
    m_meshPage = new MeshPage(m_ctx.get());
    m_scenePage = new SceneOptionsPage(m_ctx.get());

    // 页签索引与成员顺序一一对应，syncFromNode() 的门控依赖这一点
    m_tabWidget->addTab(scrollWrap(m_transformPage), tr("Transform"));
    m_tabWidget->addTab(scrollWrap(m_materialPage), tr("Material"));
    m_tabWidget->addTab(scrollWrap(m_texturePage), tr("Texture"));
    m_tabWidget->addTab(scrollWrap(m_meshPage), tr("Mesh"));
    m_tabWidget->addTab(scrollWrap(m_scenePage), tr("Scene"));
}

void NodeEditorDock::changeEvent(QEvent* event)
{
    if (event && event->type() == QEvent::LanguageChange)
        retranslateUI();
    QDockWidget::changeEvent(event);
}

void NodeEditorDock::retranslateUI()
{
    const QString title = tr("Node Editor");
    setWindowTitle(title);
    // View 菜单项文本跟随 Dock 标题
    toggleViewAction()->setText(title);

    // 页签标题与各页内的分组名/按钮文本都是构建时写入的 tr() 结果，无法逐条
    // 替换：这里按当前语言重建所有页（页构造函数会重新绑定全部控件指针），
    // 再用 syncFromNode() 把当前节点的值回填回去。
    const int currentTab = m_tabWidget ? m_tabWidget->currentIndex() : 0;
    rebuildTabs();
    if (m_tabWidget && m_tabWidget->count() > 0)
        m_tabWidget->setCurrentIndex(qBound(0, currentTab, m_tabWidget->count() - 1));
    syncFromNode();
}

void NodeEditorDock::setNode(osg::Node* node)
{
    // 同一目标的重复设置直接返回：撤销/重做刷新场景树时会再次把当前节点
    // 送回来，若照旧 flushPendingEdits()，提交动作会在撤销栈 indexChanged
    // 的回调里重入自己（push -> indexChanged -> setNode -> flush -> push），
    // 形成无限递归直至栈溢出。
    if (m_currentNode.get() == node)
        return;

    // 先提交切换前的未决编辑（实时预览尚未落盘的修改），
    // 避免旧节点的修改丢失或误挂到新节点
    flushPendingEdits();
    m_currentNode = node;
    syncFromNode();
}

void NodeEditorDock::resyncNodeAfterUndo()
{
    // undo/redo 可能还原 UV 数组：上次提交值的 no-op 缓存失效，
    // 撤销后重新提交相同值仍能生效
    if (m_texturePage)
        m_texturePage->invalidateAppliedCache();

    if (!m_currentNode.valid()) return;

    osg::Node* cur = m_currentNode.get();
    osg::Node* sceneRoot = m_ctx->view ? m_ctx->view->getSceneData() : nullptr;
    if (cur == sceneRoot || cur->getNumParents() > 0)
    {
        // 仍在场景图内：撤销/重做恢复了变换/材质/UV 等状态，面板同步显示
        // 实际值。否则后续编辑会基于陈旧的控件值重新应用已撤销的修改。
        syncFromNode();
        return;
    }

    // 当前节点已被撤销操作移出场景（典型场景：“居中/落地”自动插入的
    // 包裹 MatrixTransform）。回退到它包裹的原始子节点，让后续编辑继续
    // 作用于真实模型而不是孤立的包裹层。
    // 注意：WrapNodeCommand 撤销时已把子节点移回父节点，包裹层此时不再
    // 持有子节点，因此优先使用包裹前记录的原始节点。
    if (auto* wrapper = dynamic_cast<osg::MatrixTransform*>(cur))
    {
        if (wrapper->getNumChildren() == 1)
        {
            osg::Node* child = wrapper->getChild(0);
            setNode(child);
            // 通知外部刷新场景树并选中回退后的真实节点，避免 MainWindow
            // 因旧选中项（孤立的包裹层）不在场景中而清空编辑目标
            emit nodeEdited(child);
            return;
        }
    }
    if (m_wrapUndoTarget.valid())
    {
        osg::Node* target = m_wrapUndoTarget.get();
        m_wrapUndoTarget = nullptr;
        if (target->getNumParents() > 0)
        {
            setNode(target);
            emit nodeEdited(target);
            return;
        }
    }
    m_wrapUndoTarget = nullptr;
    setNode(nullptr);
}

osg::Node* NodeEditorDock::effectiveNode() const
{
    if (m_currentNode.valid()) return m_currentNode.get();
    return m_ctx->view ? m_ctx->view->getSceneData() : nullptr;
}

void NodeEditorDock::flushPendingEdits()
{
    if (m_transformPage) m_transformPage->flushPending();
    if (m_materialPage) m_materialPage->flushPending();
}

void NodeEditorDock::updateTargetLabel()
{
    if (!m_targetLabel) return;

    if (m_currentNode.valid())
    {
        osg::Node* node = m_currentNode.get();
        const QString name = node->getName().empty()
            ? tr("(unnamed)") : QString::fromStdString(node->getName());
        m_targetLabel->setText(tr("Edit target: %1 (%2)")
            .arg(name).arg(QString::fromLatin1(node->className())));
    }
    else if (m_ctx->view && m_ctx->view->getSceneData())
    {
        m_targetLabel->setText(tr("No node selected \u2014 select a node in the tree or 3D view to enable editing."));
    }
    else
    {
        m_targetLabel->clear();
    }
}

void NodeEditorDock::syncFromNode()
{
    // Scene 页签是场景级的，始终可用
    if (m_scenePage) m_scenePage->sync();

    // 节点级页签仅在显式选中节点时启用：未选中时编辑器不再静默作用于
    // 整个场景（防止简化/翻转/换材质等破坏性操作误伤全模型）。
    const bool hasExplicitTarget = m_currentNode.valid();
    if (m_tabWidget)
    {
        m_tabWidget->setTabEnabled(0, hasExplicitTarget);  // Transform
        m_tabWidget->setTabEnabled(1, hasExplicitTarget);  // Material
        m_tabWidget->setTabEnabled(2, hasExplicitTarget);  // Texture
        m_tabWidget->setTabEnabled(3, hasExplicitTarget);  // Mesh
    }

    updateTargetLabel();

    if (!hasExplicitTarget)
    {
        // Switch to Scene tab if a node-level tab was active
        if (m_tabWidget && m_tabWidget->currentIndex() < 4)
            m_tabWidget->setCurrentIndex(4);
        return;
    }

    if (m_transformPage) m_transformPage->sync();
    if (m_materialPage) m_materialPage->sync();
    if (m_texturePage) m_texturePage->sync();
    if (m_meshPage) m_meshPage->sync();
}

void NodeEditorDock::syncSceneOptions()
{
    if (m_scenePage) m_scenePage->sync();
}
