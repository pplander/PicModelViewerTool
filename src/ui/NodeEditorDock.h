#pragma once

#include <QDockWidget>

#include "ui/editor/NodeEditorContext.h"

#include <osg/Node>
#include <osg/observer_ptr>

#include <memory>

class QLabel;
class QTabWidget;
class OSGWidget;
class QUndoStack;
class MaterialPage;
class MeshPage;
class SceneOptionsPage;
class TexturePage;
class TransformPage;

// 节点编辑器 Dock：只保留"编辑目标"和页签容器两件事。
// 每个页签的编辑逻辑在 ui/editor/*Page 中独立实现，通过 NodeEditorContext
// 拿到撤销栈、编辑目标与场景刷新回调。
class NodeEditorDock : public QDockWidget
{
    Q_OBJECT

public:
    explicit NodeEditorDock(OSGWidget* osgWidget, QUndoStack* undoStack, QWidget* parent = nullptr);

    void setNode(osg::Node* node);
    osg::Node* getCurrentNode() const { return m_currentNode.get(); }

    void syncFromNode();
    // 只刷新 Scene 页签的场景级开关（光照等）：键盘快捷键改了渲染状态后
    // 用它回写勾选，而不像 syncFromNode 那样连节点级页签一起重置
    void syncSceneOptions();

signals:
    void nodeEdited(osg::Node* node);

protected:
    void changeEvent(QEvent* event) override;

private:
    void setupUI();
    void rebuildTabs();
    void retranslateUI();
    osg::Node* effectiveNode() const;
    // 撤销/重做后校正编辑目标：自动包裹的 MatrixTransform 被撤销后会脱离
    // 场景图，此时回退到其包裹的原始节点，避免继续编辑孤立节点。
    void resyncNodeAfterUndo();
    // 切换编辑目标前提交未决的实时预览修改
    void flushPendingEdits();
    void updateTargetLabel();

    std::unique_ptr<NodeEditorContext> m_ctx;
    QTabWidget* m_tabWidget = nullptr;
    // 编辑目标标签：始终显示当前编辑对象，避免未选中时误操作整个场景
    QLabel* m_targetLabel = nullptr;
    osg::observer_ptr<osg::Node> m_currentNode;
    // 自动包裹 MatrixTransform 前的原始节点（撤销后回退编辑目标用）
    osg::observer_ptr<osg::Node> m_wrapUndoTarget;

    // 页签指针随 rebuildTabs() 重建，顺序与页签索引一一对应
    TransformPage* m_transformPage = nullptr;
    MaterialPage* m_materialPage = nullptr;
    TexturePage* m_texturePage = nullptr;
    MeshPage* m_meshPage = nullptr;
    SceneOptionsPage* m_scenePage = nullptr;
};
