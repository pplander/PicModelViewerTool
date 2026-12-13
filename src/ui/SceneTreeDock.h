#pragma once

#include <QDockWidget>
#include <QTreeView>
#include <QStandardItemModel>
#include <QList>
#include <QSet>

#include <osg/Node>
#include <osg/observer_ptr>

class QMenu;

class SceneTreeDock : public QDockWidget
{
    Q_OBJECT

public:
    explicit SceneTreeDock(QWidget* parent = nullptr);

    // 列布局：名称 / 类型 / 可见性（小眼睛按钮）/ 展开折叠
    static constexpr int kNodeColumn = 0;
    static constexpr int kTypeColumn = 1;
    static constexpr int kVisibilityColumn = 2;
    static constexpr int kExpandColumn = 3;

    // 小眼睛状态：可见 / 自身隐藏（可点恢复）/ 被祖先隐藏
    // （父节点隐藏时子节点也视为隐藏，但子节点自己的 NodeMask 不改，
    //  点被遮住的子节点会向上把隐藏的祖先一并显示出来）
    enum class VisibilityState
    {
        Visible,
        HiddenSelf,
        HiddenByAncestor
    };
    // 状态存在小眼睛项的自定义 role 上，供点击处理与测试读取
    static constexpr int kVisibilityStateRole = Qt::UserRole + 1;

    void updateTree(osg::Node* node);
    void clearTree();
    void selectNode(osg::Node* node);

    // 行右键菜单：显示/隐藏 + 展开/折叠（动作触发即生效，可见性仍经
    // nodeVisibilityToggled 交给撤销栈）。返回值为新分配的菜单，调用方
    // exec 后负责 delete；测试直接调用以避免模态循环。
    QMenu* createContextMenu(const QModelIndex& index);

signals:
    void nodeSelected(osg::Node* node);
    // 点小眼睛切换可见性。可见性变更需要撤销记录，交给外部 push
    // VisibilityCommand（撤销/重做后由 indexChanged 重建树刷新图标）。
    // ancestorsToShow：仅在 visible=true 时非空，是需要一并打开的隐藏祖先
    // （自顶向下），用于“被父级遮住时点子节点，顺带把祖先显示出来”。
    // 参数为裸指针列表，只用于直连槽，不要改成队列连接（未注册 metatype）。
    void nodeVisibilityToggled(osg::Node* node, bool visible,
                               const QList<osg::Node*>& ancestorsToShow);

protected:
    void changeEvent(QEvent* event) override;

private:
    void setupUI();
    void onContextMenuRequested(const QPoint& pos);
    // 可见性切换请求（点小眼睛 / 右键菜单共用）：自身可见则隐藏，否则
    // 请求显示，并把沿途隐藏的祖先一并带上（自顶向下）
    void requestVisibilityToggle(const QModelIndex& index);
    // 展开/折叠请求（点展开列 / 右键菜单共用），叶子节点忽略
    void toggleExpanded(const QModelIndex& nameIndex);
    // 展开状态变化后刷新该行的展开/折叠图标（键盘展开、expandToDepth 也走这里）
    void updateExpandCell(const QModelIndex& nameIndex, bool expanded);
    // 建树后兜底同步整棵树的展开图标，不依赖 expanded() 信号的时序
    void syncExpandIcons(const QModelIndex& parent = QModelIndex());
    osg::Node* nodeFromNameIndex(const QModelIndex& nameIndex) const;
    // 该行沿途 NodeMask 为 0 的祖先（自顶向下），供“一并显示”使用
    QList<osg::Node*> hiddenAncestorsOf(const QModelIndex& nameIndex) const;
    // 列宽布局：名称列 Stretch 占满、类型列固定宽度。模型列数变化会把
    // 逐列模式重置为 Interactive，所以每次重建表头后都要重新应用
    void applyHeaderLayout();
    // 清空行并刷新表头文本（保留列，避免 QHeaderView 重建分区表）
    void resetModel();
    void buildTree(const osg::Node* node, QStandardItem* parentItem, bool ancestorsVisible);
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
