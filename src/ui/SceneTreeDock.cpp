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
#include <QIcon>
#include <QBrush>
#include <QAction>
#include <QMenu>

#include <functional>
#include <memory>

namespace
{
// 小眼睛列的图标：可见=睁眼，自身隐藏=划掉的眼睛，
// 被祖先遮住=灰色的睁眼（自身状态仍是可见，只是不参与渲染）
QIcon visibilityIcon(SceneTreeDock::VisibilityState state)
{
    static const QIcon shownIcon(QStringLiteral(":/icons/eye.svg"));
    static const QIcon hiddenIcon(QStringLiteral(":/icons/hide-node.svg"));
    static const QIcon mutedIcon(QStringLiteral(":/icons/eye-muted.svg"));
    switch (state)
    {
    case SceneTreeDock::VisibilityState::Visible: return shownIcon;
    case SceneTreeDock::VisibilityState::HiddenSelf: return hiddenIcon;
    case SceneTreeDock::VisibilityState::HiddenByAncestor: return mutedIcon;
    }
    return shownIcon;
}

// 隐藏节点的名称/类型置灰，不用展开节点也能看出它不参与渲染
const QBrush& mutedTextBrush()
{
    static const QBrush brush(QColor(140, 140, 140));
    return brush;
}

// 展开/折叠列的图标：折叠状态显示右向箭头（点击展开），
// 展开状态显示下向箭头（点击折叠）
const QIcon& expandIcon()
{
    static const QIcon icon(QStringLiteral(":/icons/expand.svg"));
    return icon;
}

const QIcon& collapseIcon()
{
    static const QIcon icon(QStringLiteral(":/icons/collapse.svg"));
    return icon;
}
}

SceneTreeDock::SceneTreeDock(QWidget* parent)
    : QDockWidget(tr("Scene Tree"), parent)
{
    setupUI();
}

void SceneTreeDock::setupUI()
{
    m_treeView = new QTreeView(this);
    m_model = new QStandardItemModel(this);
    m_model->setHorizontalHeaderLabels(QStringList() << tr("Node") << tr("Type")
                                                     << QString() << QString());

    m_treeView->setModel(m_model);
    m_treeView->setAlternatingRowColors(false);
    m_treeView->setIndentation(14);
    m_treeView->setUniformRowHeights(true);
    m_treeView->setSelectionBehavior(QAbstractItemView::SelectRows);
    applyHeaderLayout();
    m_treeView->setEditTriggers(QAbstractItemView::NoEditTriggers);

    connect(m_treeView, &QTreeView::clicked, this, &SceneTreeDock::onItemClicked);
    // 展开/折叠列按钮与右键菜单都靠这里刷新箭头；键盘与 expandToDepth
    // 引起的展开也会走到，保证图标与 view 状态一致
    connect(m_treeView, &QTreeView::expanded, this, [this](const QModelIndex& index) {
        updateExpandCell(index, true);
    });
    connect(m_treeView, &QTreeView::collapsed, this, [this](const QModelIndex& index) {
        updateExpandCell(index, false);
    });
    m_treeView->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_treeView, &QTreeView::customContextMenuRequested,
            this, &SceneTreeDock::onContextMenuRequested);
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
    // 名称列占满剩余宽度（名称不被截断），类型列固定窄列，
    // 可见性列固定成只放得下一个图标点的窄列
    header->setStretchLastSection(false);
    header->setSectionResizeMode(kNodeColumn, QHeaderView::Stretch);
    header->setSectionResizeMode(kTypeColumn, QHeaderView::Fixed);
    header->resizeSection(kTypeColumn, 96);
    header->setSectionResizeMode(kVisibilityColumn, QHeaderView::Fixed);
    header->resizeSection(kVisibilityColumn, 26);
    header->setSectionResizeMode(kExpandColumn, QHeaderView::Fixed);
    header->resizeSection(kExpandColumn, 26);
    header->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
}

// 清空并重置表头文本。QStandardItemModel::clear() 会连同列一起删除，
// 列数从 0 变回 3 时 QHeaderView 重建分区表，把逐列的 ColumnResizeMode
// 与固定宽度重置为默认（Interactive/100px），表头就会停在各列 100px、
// 右侧留出空白。因此这里只删行、保留列，重新应用一次列宽布局。
void SceneTreeDock::resetModel()
{
    m_model->removeRows(0, m_model->rowCount());
    m_model->setHeaderData(kNodeColumn, Qt::Horizontal, tr("Node"));
    m_model->setHeaderData(kTypeColumn, Qt::Horizontal, tr("Type"));
    // 可见性与展开列不需要表头文字，但必须显式清空，否则语言切换后残留旧标题
    m_model->setHeaderData(kVisibilityColumn, Qt::Horizontal, QString());
    m_model->setHeaderData(kExpandColumn, Qt::Horizontal, QString());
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
        buildTree(node, m_model->invisibleRootItem(), true);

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

        // 恢复展开状态后兜底同步一次箭头（不假定 expanded() 信号的覆盖范围）
        syncExpandIcons();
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

void SceneTreeDock::buildTree(const osg::Node* node, QStandardItem* parentItem,
                              bool ancestorsVisible)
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

    // 小眼睛列：图标反映节点**自身**的 NodeMask，但最终是否参与渲染还要看
    // 祖先链（父节点隐藏时整棵子树不渲染）。被祖先遮住的子节点仍然可点，
    // 点击会请求把隐藏的祖先一并打开（见 requestVisibilityToggle）。
    const bool selfVisible = node->getNodeMask() != 0;
    const bool effectiveVisible = ancestorsVisible && selfVisible;
    VisibilityState state = VisibilityState::Visible;
    if (!selfVisible)
        state = VisibilityState::HiddenSelf;
    else if (!ancestorsVisible)
        state = VisibilityState::HiddenByAncestor;

    auto* visibilityItem = new QStandardItem;
    visibilityItem->setIcon(visibilityIcon(state));
    visibilityItem->setEditable(false);
    visibilityItem->setTextAlignment(Qt::AlignCenter);
    visibilityItem->setData(nodePtr, Qt::UserRole);
    visibilityItem->setData(static_cast<int>(state), kVisibilityStateRole);
    if (state == VisibilityState::Visible)
    {
        visibilityItem->setToolTip(tr("Hide Node"));
    }
    else if (state == VisibilityState::HiddenSelf)
    {
        visibilityItem->setToolTip(tr("Show Node"));
    }
    else
    {
        // 被祖先遮住：仍然可点，点了会把隐藏的祖先一并打开
        visibilityItem->setToolTip(tr("Hidden by a parent node (click to show it)"));
    }

    // 展开/折叠列：只有真正能展开的分组给可点箭头，叶子留空。
    // 注意 Geode（含 Billboard/Impostor）虽然也派生自 Group，但它的 children
    // 是 Drawable，不能当 Node 递归，否则场景树里会冒出无法编辑的假行
    const osg::Group* group = node->asGroup();
    const bool expandable = group && group->getNumChildren() > 0 && !node->asGeode();
    auto* expandItem = new QStandardItem;
    expandItem->setEditable(false);
    expandItem->setTextAlignment(Qt::AlignCenter);
    expandItem->setData(nodePtr, Qt::UserRole);
    if (expandable)
    {
        // 新建行默认折叠，因此初始图标是“点击展开”；后续由 view 的
        // expanded()/collapsed() 信号与 syncExpandIcons() 同步成实际状态
        expandItem->setIcon(expandIcon());
        expandItem->setToolTip(tr("Expand"));
    }

    if (!effectiveVisible)
    {
        nameItem->setForeground(mutedTextBrush());
        typeItem->setForeground(mutedTextBrush());
    }

    QList<QStandardItem*> rowItems;
    rowItems << nameItem << typeItem << visibilityItem << expandItem;
    parentItem->appendRow(rowItems);

    // If it's a group, recurse into children
    if (expandable)
    {
        for (unsigned int i = 0; i < group->getNumChildren(); ++i)
        {
            buildTree(group->getChild(i), nameItem, effectiveVisible);
        }
    }
}

void SceneTreeDock::onItemClicked(const QModelIndex& index)
{
    const QModelIndex nameIndex = m_model->index(index.row(), kNodeColumn, index.parent());
    osg::Node* node = nodeFromNameIndex(nameIndex);
    if (!node) return;

    if (index.column() == kVisibilityColumn)
    {
        // 可见性变更必须有撤销记录，交给外部 push VisibilityCommand；
        // 命令提交后场景树经 indexChanged 重建，图标随之刷新
        requestVisibilityToggle(index);
        return;
    }

    if (index.column() == kExpandColumn)
    {
        toggleExpanded(nameIndex);
        return;
    }

    emit nodeSelected(node);
}

void SceneTreeDock::requestVisibilityToggle(const QModelIndex& index)
{
    const QModelIndex nameIndex = m_model->index(index.row(), kNodeColumn, index.parent());
    osg::Node* node = nodeFromNameIndex(nameIndex);
    if (!node) return;

    const QModelIndex visIndex = m_model->index(index.row(), kVisibilityColumn, index.parent());
    const auto state = static_cast<VisibilityState>(visIndex.data(kVisibilityStateRole).toInt());
    // 可见 → 隐藏；其余两种情况都是“要让这个节点变可见”：
    // 被父级遮住时向上把隐藏的祖先一并打开，否则点了子节点也看不到东西
    const bool visible = state != VisibilityState::Visible;
    const QList<osg::Node*> hiddenAncestors =
        visible ? hiddenAncestorsOf(nameIndex) : QList<osg::Node*>();
    emit nodeVisibilityToggled(node, visible, hiddenAncestors);
}

void SceneTreeDock::toggleExpanded(const QModelIndex& nameIndex)
{
    if (!nameIndex.isValid()) return;
    // 叶子节点没有展开语义（右键菜单里这一项也会置灰）
    if (m_model->rowCount(nameIndex) == 0) return;
    m_treeView->setExpanded(nameIndex, !m_treeView->isExpanded(nameIndex));
}

void SceneTreeDock::updateExpandCell(const QModelIndex& nameIndex, bool expanded)
{
    const QModelIndex expandIndex = m_model->index(nameIndex.row(), kExpandColumn, nameIndex.parent());
    QStandardItem* item = m_model->itemFromIndex(expandIndex);
    if (!item) return;

    if (m_model->rowCount(nameIndex) == 0)
    {
        // 叶子节点：清空箭头，避免出现“有箭头但点不开”的假象
        item->setIcon(QIcon());
        item->setToolTip(QString());
        return;
    }

    item->setIcon(expanded ? collapseIcon() : expandIcon());
    item->setToolTip(expanded ? tr("Collapse") : tr("Expand"));
}

void SceneTreeDock::syncExpandIcons(const QModelIndex& parent)
{
    const int rows = m_model->rowCount(parent);
    for (int r = 0; r < rows; ++r)
    {
        const QModelIndex nameIndex = m_model->index(r, kNodeColumn, parent);
        updateExpandCell(nameIndex, m_treeView->isExpanded(nameIndex));
        syncExpandIcons(nameIndex);
    }
}

osg::Node* SceneTreeDock::nodeFromNameIndex(const QModelIndex& nameIndex) const
{
    if (!nameIndex.isValid()) return nullptr;
    if (nameIndex.column() != kNodeColumn) return nullptr;
    const QVariant data = m_model->data(nameIndex, Qt::UserRole);
    if (!data.isValid()) return nullptr;
    return reinterpret_cast<osg::Node*>(data.value<quintptr>());
}

QList<osg::Node*> SceneTreeDock::hiddenAncestorsOf(const QModelIndex& nameIndex) const
{
    QList<osg::Node*> ancestors;
    for (QModelIndex p = nameIndex.parent(); p.isValid(); p = p.parent())
    {
        const QModelIndex nameP = m_model->index(p.row(), kNodeColumn, p.parent());
        osg::Node* ancestor = nodeFromNameIndex(nameP);
        if (ancestor && ancestor->getNodeMask() == 0)
            ancestors.prepend(ancestor); // 自顶向下排列
    }
    return ancestors;
}

void SceneTreeDock::onContextMenuRequested(const QPoint& pos)
{
    const QModelIndex hit = m_treeView->indexAt(pos);
    if (!hit.isValid()) return;

    const QModelIndex nameHit = m_model->index(hit.row(), kNodeColumn, hit.parent());
    osg::Node* node = nodeFromNameIndex(nameHit);
    if (!node) return;

    // 与单击一致先切当前项（高亮/属性面板跟随右键目标）；切选中可能
    // 提交未决编辑并重建树，因此之后按节点指针重新解析索引
    if (m_treeView->currentIndex() != nameHit)
        m_treeView->setCurrentIndex(nameHit);

    const QModelIndex fresh = findIndexForNode(node);
    if (!fresh.isValid()) return;

    std::unique_ptr<QMenu> menu(createContextMenu(fresh));
    if (!menu) return;
    menu->exec(m_treeView->viewport()->mapToGlobal(pos));
}

QMenu* SceneTreeDock::createContextMenu(const QModelIndex& index)
{
    const QModelIndex nameIndex = m_model->index(index.row(), kNodeColumn, index.parent());
    osg::Node* node = nodeFromNameIndex(nameIndex);
    if (!node) return nullptr;

    const QModelIndex visIndex = m_model->index(nameIndex.row(), kVisibilityColumn, nameIndex.parent());
    const auto state = static_cast<VisibilityState>(visIndex.data(kVisibilityStateRole).toInt());
    const bool show = state != VisibilityState::Visible;
    // 预先算出“显示”时要一并打开的祖先：动作触发后树可能已重建，
    // 但节点指针仍有效，这样菜单在重建前后语义一致
    const QList<osg::Node*> hiddenAncestors =
        show ? hiddenAncestorsOf(nameIndex) : QList<osg::Node*>();

    auto* menu = new QMenu;
    const osg::observer_ptr<osg::Node> nodeRef(node);

    QAction* visibilityAction = menu->addAction(show ? tr("Show Node") : tr("Hide Node"));
    connect(visibilityAction, &QAction::triggered, this, [this, nodeRef, show, hiddenAncestors] {
        if (osg::Node* target = nodeRef.get())
            emit nodeVisibilityToggled(target, show, hiddenAncestors);
    });

    const bool expandable = m_model->rowCount(nameIndex) > 0;
    QAction* expandAction = menu->addAction(m_treeView->isExpanded(nameIndex) ? tr("Collapse")
                                                                             : tr("Expand"));
    expandAction->setEnabled(expandable);
    connect(expandAction, &QAction::triggered, this, [this, nodeRef] {
        osg::Node* target = nodeRef.get();
        if (!target) return;
        // 触发时按节点指针重新解析，避开菜单打开期间树被重建
        const QModelIndex fresh = findIndexForNode(target);
        if (fresh.isValid()) toggleExpanded(fresh);
    });

    return menu;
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
