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
    setWidget(m_tabWidget);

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
    m_currentNode = node;
    syncFromNode();
}

void NodeEditorDock::resyncNodeAfterUndo()
{
    if (!m_currentNode.valid()) return;

    osg::Node* cur = m_currentNode.get();
    osg::Node* sceneRoot = m_osgWidget ? m_osgWidget->getSceneData() : nullptr;
    if (cur == sceneRoot || cur->getNumParents() > 0)
        return;  // 仍在场景图内，无需处理

    // 当前节点已被撤销操作移出场景（典型场景：“居中/落地”自动插入的
    // 包裹 MatrixTransform）。回退到它包裹的原始子节点，让后续编辑继续
    // 作用于真实模型而不是孤立的包裹层。
    // 注意：WrapNodeCommand 撤销时已把子节点移回父节点，包裹层此时不再
    // 持有子节点， поэтому优先使用包裹前记录的原始节点。
    if (auto* wrapper = dynamic_cast<osg::MatrixTransform*>(cur))
    {
        if (wrapper->getNumChildren() == 1)
        {
            setNode(wrapper->getChild(0));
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

void NodeEditorDock::syncFromNode()
{
    osg::Node* node = effectiveNode();

    // Scene tab is always active (scene-level, not node-level)
    syncSceneUI();

    const bool hasTarget = (node != nullptr);
    m_tabWidget->setTabEnabled(0, hasTarget);  // Transform
    m_tabWidget->setTabEnabled(1, hasTarget);  // Material
    m_tabWidget->setTabEnabled(2, hasTarget);  // Texture
    m_tabWidget->setTabEnabled(3, hasTarget);  // Mesh

    if (!hasTarget)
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

