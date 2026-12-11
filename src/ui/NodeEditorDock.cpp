#include "ui/NodeEditorDock.h"
#include "render/OSGWidget.h"
#include "commands/EditCommand.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGroupBox>
#include <QFormLayout>
#include <QFileDialog>
#include <QMessageBox>
#include <QColorDialog>
#include <QPixmap>
#include <QImage>
#include <QGridLayout>
#include <QTemporaryDir>
#include <QScrollArea>
#include <QSpacerItem>
#include <QHash>
#include <QEvent>

#include <osg/MatrixTransform>
#include <osg/PositionAttitudeTransform>
#include <osg/Geode>
#include <osg/Geometry>
#include <osg/TexEnv>
#include <osg/TexMat>
#include <osg/BoundingBox>
#include <functional>
#include <osgDB/ReadFile>
#include <osgDB/FileUtils>
#include <osg/PolygonMode>
#include <osg/PolygonOffset>
#include <osg/BlendFunc>
#include <osg/CullFace>
#include <osg/Point>
#include <osg/Depth>
#include <osg/ShadeModel>
#include <osg/LineWidth>
#include <osg/PolygonOffset>
#include <osgUtil/Simplifier>
#include <osgUtil/SmoothingVisitor>
#include <osg/NodeVisitor>
#include <osg/PrimitiveSet>
#include <cmath>
#include <map>
#include <tuple>

// NodeEditorDock 主实现：构造、页面骨架、节点绑定与通用控件辅助。

// ============================================================================
// Construction
// ============================================================================

NodeEditorDock::NodeEditorDock(OSGWidget* osgWidget, QUndoStack* undoStack, QWidget* parent)
    : QDockWidget(tr("Node Editor"), parent)
    , m_osgWidget(osgWidget)
    , m_undoStack(undoStack)
{
    setupUI();

    // 撤销/重做可能重建场景结构，需要重新校验编辑目标是否仍在场景中
    if (m_undoStack)
        connect(m_undoStack, &QUndoStack::indexChanged, this,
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

    // 实时预览的防抖提交定时器：300ms 内的连续修改合并为一条撤销命令
    m_transformPreviewTimer = new QTimer(this);
    m_transformPreviewTimer->setSingleShot(true);
    m_transformPreviewTimer->setInterval(300);
    connect(m_transformPreviewTimer, &QTimer::timeout, this, &NodeEditorDock::commitTransformEdit);

    m_materialPreviewTimer = new QTimer(this);
    m_materialPreviewTimer->setSingleShot(true);
    m_materialPreviewTimer->setInterval(300);
    connect(m_materialPreviewTimer, &QTimer::timeout, this, &NodeEditorDock::commitMaterialEdit);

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

    m_tabWidget->addTab(scrollWrap(createTransformTab()), tr("Transform"));
    m_tabWidget->addTab(scrollWrap(createMaterialTab()), tr("Material"));
    m_tabWidget->addTab(scrollWrap(createTextureTab()), tr("Texture"));
    m_tabWidget->addTab(scrollWrap(createMeshTab()), tr("Mesh"));
    m_tabWidget->addTab(scrollWrap(createSceneTab()), tr("Scene"));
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
    // 替换：这里按当前语言重建所有页（create*Tab 会重新绑定全部控件指针），
    // 再用 syncFromNode() 把当前节点的值回填回去。
    const int currentTab = m_tabWidget ? m_tabWidget->currentIndex() : 0;
    rebuildTabs();
    if (m_tabWidget && m_tabWidget->count() > 0)
        m_tabWidget->setCurrentIndex(qBound(0, currentTab, m_tabWidget->count() - 1));
    syncFromNode();
}

void NodeEditorDock::setButtonColor(QPushButton* btn, const osg::Vec4& color)
{
    int r = static_cast<int>(color.r() * 255);
    int g = static_cast<int>(color.g() * 255);
    int b = static_cast<int>(color.b() * 255);
    int a = static_cast<int>(color.a() * 255);
    QColor c(r, g, b, a);
    // Use stylesheet for color indicator buttons - QPalette is overridden by theme QSS.
    // Widget-level stylesheet takes priority over application-level QSS.
    QString textColor = (r + g + b) / 3 < 128 ? "white" : "black";
    btn->setStyleSheet(
        QString("QPushButton { background-color: %1; color: %2; "
                "border: 1px solid #666; border-radius: 3px; padding: 2px 6px; }"
                "QPushButton:hover { border: 2px solid #aaa; }")
            .arg(c.name(QColor::HexArgb), textColor));
    btn->setText(QString("%1, %2, %3, %4").arg(r).arg(g).arg(b).arg(a));
    btn->setProperty("osg_color", c);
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
    m_uvAppliedValid = false;

    if (!m_currentNode.valid()) return;

    osg::Node* cur = m_currentNode.get();
    osg::Node* sceneRoot = m_osgWidget ? m_osgWidget->getSceneData() : nullptr;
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
    return m_osgWidget ? m_osgWidget->getSceneData() : nullptr;
}

void NodeEditorDock::flushPendingEdits()
{
    commitTransformEdit();
    commitMaterialEdit();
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
    else if (m_osgWidget && m_osgWidget->getSceneData())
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
    osg::Node* node = effectiveNode();

    // Scene tab is always active (scene-level, not node-level)
    syncSceneUI();

    // 节点级页签仅在显式选中节点时启用：未选中时编辑器不再静默作用于
    // 整个场景（防止简化/翻转/换材质等破坏性操作误伤全模型）。
    const bool hasExplicitTarget = m_currentNode.valid();
    m_tabWidget->setTabEnabled(0, hasExplicitTarget);  // Transform
    m_tabWidget->setTabEnabled(1, hasExplicitTarget);  // Material
    m_tabWidget->setTabEnabled(2, hasExplicitTarget);  // Texture
    m_tabWidget->setTabEnabled(3, hasExplicitTarget);  // Mesh

    updateTargetLabel();

    if (!hasExplicitTarget)
    {
        // Switch to Scene tab if a node-level tab was active
        if (m_tabWidget->currentIndex() < 4)
            m_tabWidget->setCurrentIndex(4);
        return;
    }

    updateTransformUI();
    updateMaterialUI();
    updateTextureUI();
    updateMeshUI();
}

