#pragma once

#include <osg/BoundingBox>
#include <osg/Geode>
#include <osg/Matrix>

// 选中高亮的可视化构建：包围盒求解、局部→场景坐标换算、线框几何。
// 纯函数、不持有场景状态，OSGWidget 只负责把结果挂到覆盖层。
class HighlightBuilder
{
public:
    // 高亮覆盖层的节点掩码：拾取与场景树都必须排除这些节点。
    // 必须与 OSGWidget::HIGHLIGHT_NODE_MASK 保持一致。
    static constexpr unsigned int kMask = 0x80000000u;

    // 节点局部坐标系下的包围盒：
    // - Group / Transform：直接遍历子节点（跳过自身变换，得到局部包围盒）
    // - 叶子节点：直接接受该节点
    static osg::BoundingBox localBounds(osg::Node* node);

    // 节点局部 → 场景内容根的变换矩阵（遇到内容根即停止，排除相机视图矩阵）
    static osg::Matrix localToScene(osg::Node* node, const osg::Node* sceneRoot);

    // 世界坐标系下的包围盒 → 蓝色线框 Geode（带高亮节点掩码）
    static osg::Geode* buildBoundingBoxGeode(const osg::BoundingBox& bb);
};
