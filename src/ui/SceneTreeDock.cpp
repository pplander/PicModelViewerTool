#include "ui/SceneTreeDock.h"
#include "render/OSGWidget.h"

#include <osg/Node>
#include <osg/Group>
#include <osg/Geode>
#include <osg/MatrixTransform>
#include <osg/PositionAttitudeTransform>
#include <osg/LOD>
#include <osg/Switch>
#include <osg/ProxyNode>

#include <QHeaderView>
#include <QItemSelectionModel>
#include <QSignalBlocker>
#include <QEvent>

#include <functional>

SceneTreeDock::SceneTreeDock(QWidget* parent)
    : QDockWidget(tr("Scene Tree"), parent)
{
    setupUI();
}

void SceneTreeDock::setupUI()
{
    m_treeView = new QTreeView(this);
    m_model = new QStandardItemModel(this);
    m_model->setHorizontalHeaderLabels(QStringList() << tr("Node") << tr("Type"));

    m_treeView->setModel(m_model);
    m_treeView->setAlternatingRowColors(false);
    m_treeView->setIndentation(14);
    m_treeView->setUniformRowHeights(true);
    m_treeView->setSelectionBehavior(QAbstractItemView::SelectRows);
    applyHeaderLayout();
    m_treeView->setEditTriggers(QAbstractItemView::NoEditTriggers);

    connect(m_treeView, &QTreeView::clicked, this, &SceneTreeDock::onItemClicked);
    connect(m_treeView->selectionModel(), &QItemSelectionModel::currentChanged, this, [this](const QModelIndex& current) {
        // Also trigger when keyboard navigation changes the current item
        if (current.isValid())
        {
            QModelIndex nameIndex = m_model->index(current.row(), 0, current.parent());
            QVariant data = m_model->data(nameIndex, Qt::UserRole);
            if (data.isValid())
            {
                osg::Node* node = reinterpret_cast<osg::Node*>(data.value<quintptr>());
                if (node)
                {
                    emit nodeSelected(node);
                }
            }
        }
    });

    setWidget(m_treeView);
}

void SceneTreeDock::applyHeaderLayout()
{
    QHeaderView* header = m_treeView->header();
    // 名称列占满剩余宽度（名称不被截断），类型列固定窄列
    header->setStretchLastSection(false);
    header->setSectionResizeMode(0, QHeaderView::Stretch);
    header->setSectionResizeMode(1, QHeaderView::Fixed);
    header->resizeSection(1, 96);
    header->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
}

// 清空并重置表头文本。QStandardItemModel::clear() 会连同列一起删除，
// 列数从 0 变回 2 时 QHeaderView 重建分区表，把逐列的 ColumnResizeMode
// 与固定宽度重置为默认（Interactive/100px），表头就会停在两列 100px、
// 右侧留出空白。因此这里只删行、保留列，重新应用一次列宽布局。
void SceneTreeDock::resetModel()
{
    m_model->removeRows(0, m_model->rowCount());
    m_model->setHeaderData(0, Qt::Horizontal, tr("Node"));
    m_model->setHeaderData(1, Qt::Horizontal, tr("Type"));
    applyHeaderLayout();
}

void SceneTreeDock::updateTree(osg::Node* node)
{
    m_lastRoot = node;

    // 重建前保存展开集与当前选中，重建后恢复（undo/redo、语言切换
    // 重建树时用户上下文不丢失）
    QSet<quintptr> expanded;
    collectExpanded(expanded);
    osg::Node* selected = currentSelectedNode();

    // 重建模型会清空当前项，恢复选中时又重新发射 currentChanged。
    // 该信号会同步回到 MainWindow 的选中处理（setNode），而 setNode 会
    // 提交未决编辑并再次 push 撤销命令，撤销栈的 indexChanged 又要求刷新
    // 场景树 —— 形成无限递归（实测栈溢出）。重建期间屏蔽选择信号。
    const QSignalBlocker selectionBlocker(m_treeView->selectionModel());

    resetModel();

    if (node)
    {
        buildTree(node, m_model->invisibleRootItem());

        if (!m_initialExpanded)
        {
            // 首次加载默认展开三层
            m_treeView->expandToDepth(3);
            m_initialExpanded = true;
        }
        else
        {
            restoreExpanded(expanded);
        }

        // 恢复选中：先展开祖先链保证可见，再设置当前项
        if (selected)
        {
            QModelIndex idx = findIndexForNode(selected);
            if (idx.isValid())
            {
                QModelIndex parent = idx.parent();
                while (parent.isValid())
                {
                    m_treeView->expand(parent);
                    parent = parent.parent();
                }
                m_treeView->setCurrentIndex(idx);
                m_treeView->scrollTo(idx, QAbstractItemView::EnsureVisible);
            }
        }
    }
}

void SceneTreeDock::clearTree()
{
    m_lastRoot = nullptr;
    m_initialExpanded = false;
    const QSignalBlocker selectionBlocker(m_treeView->selectionModel());
    resetModel();
}

void SceneTreeDock::changeEvent(QEvent* event)
{
    if (event && event->type() == QEvent::LanguageChange)
    {
        const QString title = tr("Scene Tree");
        setWindowTitle(title);
        // View 菜单里的显示/隐藏项文本跟随 Dock 标题（显式同步，不依赖 Qt 版本差异）
        toggleViewAction()->setText(title);
        // 表头与“(unnamed)”等节点文本只在建树时写入，按当前语言整体重建
        updateTree(m_lastRoot.get());
    }
    QDockWidget::changeEvent(event);
}

void SceneTreeDock::collectExpanded(QSet<quintptr>& expanded) const
{
    std::function<void(const QModelIndex&)> visit = [&](const QModelIndex& parent) {
        const int rows = m_model->rowCount(parent);
        for (int r = 0; r < rows; ++r)
        {
            const QModelIndex nameIdx = m_model->index(r, 0, parent);
            if (m_treeView->isExpanded(nameIdx))
            {
                const QVariant data = m_model->data(nameIdx, Qt::UserRole);
                if (data.isValid())
                    expanded.insert(data.value<quintptr>());
            }
            visit(nameIdx);
        }
    };
    visit(QModelIndex());
}

void SceneTreeDock::restoreExpanded(const QSet<quintptr>& expanded)
{
    if (expanded.isEmpty()) return;

    std::function<void(const QModelIndex&)> visit = [&](const QModelIndex& parent) {
        const int rows = m_model->rowCount(parent);
        for (int r = 0; r < rows; ++r)
        {
            const QModelIndex nameIdx = m_model->index(r, 0, parent);
            const QVariant data = m_model->data(nameIdx, Qt::UserRole);
            if (data.isValid() && expanded.contains(data.value<quintptr>()))
                m_treeView->expand(nameIdx);
            visit(nameIdx);
        }
    };
    visit(QModelIndex());
}

osg::Node* SceneTreeDock::currentSelectedNode() const
{
    const QModelIndex cur = m_treeView->currentIndex();
    if (!cur.isValid()) return nullptr;
    const QModelIndex nameIdx = m_model->index(cur.row(), 0, cur.parent());
    const QVariant data = m_model->data(nameIdx, Qt::UserRole);
    if (!data.isValid()) return nullptr;
    return reinterpret_cast<osg::Node*>(data.value<quintptr>());
}

void SceneTreeDock::buildTree(const osg::Node* node, QStandardItem* parentItem)
{
    if (!node) return;

    // Skip highlight overlay nodes (mask is exactly HIGHLIGHT_NODE_MASK = 0x80000000).
    // Normal nodes have mask 0xFFFFFFFF which also has this bit set,
    // so we must use == not & to only filter overlay nodes.
    if (node->getNodeMask() == OSGWidget::HIGHLIGHT_NODE_MASK)
        return;

    QString name = node->getName().empty() ? tr("(unnamed)") : QString::fromStdString(node->getName());

    // Determine type string
    QString typeStr;
    const char* typeName = node->className();
    if (typeName)
    {
        typeStr = QString(typeName);
    }
    else
    {
        typeStr = "Node";
    }

    QStandardItem* nameItem = new QStandardItem(name);
    QStandardItem* typeItem = new QStandardItem(typeStr);

    // Store the node pointer for selection
    QVariant nodePtr = QVariant::fromValue(reinterpret_cast<quintptr>(node));
    nameItem->setData(nodePtr, Qt::UserRole);

    QList<QStandardItem*> rowItems;
    rowItems << nameItem << typeItem;
    parentItem->appendRow(rowItems);

    // If it's a group, recurse into children
    const osg::Group* group = node->asGroup();
    if (group)
    {
        for (unsigned int i = 0; i < group->getNumChildren(); ++i)
        {
            buildTree(group->getChild(i), nameItem);
        }
    }
}

void SceneTreeDock::onItemClicked(const QModelIndex& index)
{
    QModelIndex nameIndex = m_model->index(index.row(), 0, index.parent());
    QVariant data = m_model->data(nameIndex, Qt::UserRole);
    if (data.isValid())
    {
        osg::Node* node = reinterpret_cast<osg::Node*>(data.value<quintptr>());
        if (node)
        {
            emit nodeSelected(node);
        }
    }
}

void SceneTreeDock::selectNode(osg::Node* node)
{
    if (!node) {
        m_treeView->clearSelection();
        return;
    }
    QModelIndex idx = findIndexForNode(node);
    if (idx.isValid())
    {
        m_treeView->setCurrentIndex(idx);
        m_treeView->scrollTo(idx, QAbstractItemView::EnsureVisible);
    }
}

QModelIndex SceneTreeDock::findIndexForNode(osg::Node* node, const QModelIndex& parent) const
{
    quintptr targetPtr = reinterpret_cast<quintptr>(node);

    int rowCount = m_model->rowCount(parent);
    for (int r = 0; r < rowCount; ++r)
    {
        QModelIndex nameIdx = m_model->index(r, 0, parent);
        QVariant data = m_model->data(nameIdx, Qt::UserRole);
        if (data.isValid() && data.value<quintptr>() == targetPtr)
        {
            return nameIdx;
        }
        // Recurse into children
        QModelIndex childResult = findIndexForNode(node, nameIdx);
        if (childResult.isValid())
            return childResult;
    }
    return QModelIndex();
}
