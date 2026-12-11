#pragma once

#include <functional>

#include <osg/Node>

class OSGWidget;
class QUndoStack;

// 各页签共享的编辑器上下文。
//
// 页签拆分后，"谁在编辑、什么时候提交、改完通知谁"仍是全局语义：如果每个
// 页各自持有一份当前节点，撤销/重做或切换选中项时就会出现页间状态错位。
// 因此这里只暴露有限的回调，真正的状态单点留在 NodeEditorDock。
struct NodeEditorContext
{
    OSGWidget* view = nullptr;   // 3D 视图：刷新与场景级渲染状态
    QUndoStack* undo = nullptr;  // 撤销栈

    // 编辑目标：显式选中节点，未选中时回退到场景根
    std::function<osg::Node*()> effectiveNode;
    // 是否显式选中了节点（节点级页签的启用条件）
    std::function<bool()> hasTarget;
    // 通知外部（主窗口）刷新场景树与选中项
    std::function<void(osg::Node*)> notifyEdited;
    // 编辑目标变更：自动包裹 MatrixTransform 后切换到包裹层
    std::function<void(osg::Node*)> setCurrentNode;
    // 记录自动包裹前的原始节点，供撤销后回退编辑目标
    std::function<void(osg::Node*)> setWrapUndoTarget;
    // 对齐操作改动了节点变换，需要把新值刷回 Transform 页
    std::function<void()> syncTransformPage;
};
