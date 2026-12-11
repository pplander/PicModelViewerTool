#pragma once

#include <QDockWidget>
#include <QTreeView>
#include <QStandardItemModel>
#include <QSet>

#include <osg/Node>
#include <osg/observer_ptr>

class SceneTreeDock : public QDockWidget
{
    Q_OBJECT

public:
    explicit SceneTreeDock(QWidget* parent = nullptr);

    void updateTree(osg::Node* node);
    void clearTree();
    void selectNode(osg::Node* node);

signals:
    void nodeSelected(osg::Node* node);

protected:
    void changeEvent(QEvent* event) override;

private:
    void setupUI();
    // 列宽布局：名称列 Stretch 占满、类型列固定宽度。模型列数变化会把
    // 逐列模式重置为 Interactive，所以每次重建表头后都要重新应用
    void applyHeaderLayout();
    // 清空行并刷新表头文本（保留列，避免 QHeaderView 重建分区表）
    void resetModel();
    void buildTree(const osg::Node* node, QStandardItem* parentItem);
    void onItemClicked(const QModelIndex& index);
    QModelIndex findIndexForNode(osg::Node* node, const QModelIndex& parent = QModelIndex()) const;
    // 展开/选中状态保持：undo/redo、语言切换重建树时先保存后恢复，
    // 以节点指针（quintptr）为 key，避免重建后用户上下文丢失
    void collectExpanded(QSet<quintptr>& expanded) const;
    void restoreExpanded(const QSet<quintptr>& expanded);
    osg::Node* currentSelectedNode() const;

    QTreeView* m_treeView;
    QStandardItemModel* m_model;
    // 是否已完成首次展开（首次加载 expandToDepth(3)，之后恢复用户展开状态）
    bool m_initialExpanded = false;

    // 当前展示的场景根：语言切换时用它按新语言重建树（“(unnamed)”等文本
    // 只在建树时写入，无法逐条替换）
    osg::observer_ptr<osg::Node> m_lastRoot;
};
