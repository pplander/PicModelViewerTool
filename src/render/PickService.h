#pragma once

#include <QSize>
#include <QtGlobal>

#include <osg/Node>
#include <osg/Vec3d>
#include <osg/ref_ptr>
#include <osgViewer/Viewer>

#include <osgUtil/LineSegmentIntersector>

class PickService
{
public:
    // 控件坐标（像素，原点左上）→ 世界射线求交。
    // 手工把窗口坐标反投影成射线后直接从内容根遍历，不依赖进入相机：
    // 后处理开启时内容挂在 RTT 相机下，从相机进入的嵌套转换会得到空求交。
    static osg::ref_ptr<osgUtil::LineSegmentIntersector> intersect(
        osgViewer::Viewer* viewer,
        osg::Node*    contentRoot,
        const QSize&  viewportSize,
        qreal         devicePixelRatio,
        int           x,
        int           y,
        unsigned int  traversalMask);

    // 命中结果里最具体的可选节点：从叶子往根走，跳过内容根、相机、
    // 高亮覆盖层以及被排除掩码屏蔽的节点。
    // 注：OSG 的求交读取接口均非 const，参数只能用可变引用。
    static osg::Node* selectableNode(osgUtil::LineSegmentIntersector& intersector,
                                     const osg::Node* contentRoot,
                                     unsigned int excludedMask);

    // 首次命中的世界坐标（无命中返回 false）
    static bool firstWorldPoint(osgUtil::LineSegmentIntersector& intersector,
                                osg::Vec3d* outPoint);
};
