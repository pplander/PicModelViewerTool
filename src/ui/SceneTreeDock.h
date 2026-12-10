#pragma once

#include <QDockWidget>
#include <QTreeView>
#include <QStandardItemModel>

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
    void buildTree(const osg::Node* node, QStandardItem* parentItem);
    void onItemClicked(const QModelIndex& index);
    QModelIndex findIndexForNode(osg::Node* node, const QModelIndex& parent = QModelIndex()) const;

    QTreeView* m_treeView;
    QStandardItemModel* m_model;

    // 当前展示的场景根：语言切换时用它按新语言重建树（“(unnamed)”等文本
    // 只在建树时写入，无法逐条替换）
    osg::observer_ptr<osg::Node> m_lastRoot;
};
