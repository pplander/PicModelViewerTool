#include "render/PickService.h"

#include <osg/Camera>
#include <osg/Viewport>
#include <osgUtil/IntersectionVisitor>

#include <algorithm>
#include <cmath>

osg::ref_ptr<osgUtil::LineSegmentIntersector> PickService::intersect(
    osgViewer::Viewer* viewer,
    osg::Node*   contentRoot,
    const QSize& viewportSize,
    qreal        devicePixelRatio,
    int          x,
    int          y,
    unsigned int traversalMask)
{
    if (!viewer || !contentRoot)
        return nullptr;

    osg::Camera* camera = viewer->getCamera();
    if (!camera || !camera->getViewport())
        return nullptr;

    const double dpr = devicePixelRatio > 0.0 ? devicePixelRatio : 1.0;
    const double px = x * dpr;
    const double py = viewportSize.height() * dpr - y * dpr; // flip Y for OpenGL

    // 与 OSG 内部 clone 的矩阵堆叠顺序保持一致：window → projection → view
    osg::Matrixd matrix;
    matrix.preMult(camera->getViewport()->computeWindowMatrix());
    matrix.preMult(camera->getProjectionMatrix());
    matrix.preMult(camera->getViewMatrix());
    osg::Matrixd inverse;
    inverse.invert(matrix);

    // 不要直接用窗口 z=1（远平面）反投影：远平面点在齐次除法后会出现
    // “除零”，端点方向可能翻向反面，因此用 z=0（近平面）与 z=0.5 两个
    // 有限深度点确定射线方向。
    const osg::Vec3d nearPoint = osg::Vec3d(px, py, 0.0) * inverse;
    const osg::Vec3d midPoint  = osg::Vec3d(px, py, 0.5) * inverse;
    osg::Vec3d direction = midPoint - nearPoint;
    const double dirLength = direction.length();
    if (dirLength < 1e-12)
        return nullptr;
    direction *= 1.0 / dirLength;

    // 起点取相机眼点而不是近平面：自动近远平面会把 near 收紧到模型表面，
    // 从近平面出发时进入面的交点比率恰好为 0 而被丢弃，最终会把“背面”
    // 当成首次命中（坐标显示错误）。透视投影下眼点→近平面点即视线方向。
    osg::Vec3d rayOrigin = nearPoint;
    {
        double fovy = 0.0, aspect = 1.0, zNear = 0.0, zFar = 0.0;
        if (camera->getProjectionMatrixAsPerspective(fovy, aspect, zNear, zFar))
        {
            osg::Vec3d eye, lookCenter, lookUp;
            camera->getViewMatrix().getLookAt(eye, lookCenter, lookUp, 1.0);
            rayOrigin = eye;
        }
    }

    const osg::BoundingSphere sceneBound = contentRoot->getBound();
    const double farDistance = std::max(1000.0, static_cast<double>(sceneBound.radius()) * 100.0)
                               + (rayOrigin - sceneBound.center()).length();
    const osg::Vec3d farPoint = rayOrigin + direction * farDistance;

    osg::ref_ptr<osgUtil::LineSegmentIntersector> intersector =
        new osgUtil::LineSegmentIntersector(rayOrigin, farPoint);
    osgUtil::IntersectionVisitor iv(intersector.get());
    iv.setTraversalMask(traversalMask);
    contentRoot->accept(iv);

    return intersector;
}

osg::Node* PickService::selectableNode(osgUtil::LineSegmentIntersector& intersector,
                                       const osg::Node* contentRoot,
                                       unsigned int excludedMask)
{
    if (!intersector.containsIntersections() || !contentRoot)
        return nullptr;

    osgUtil::LineSegmentIntersector::Intersections intersections = intersector.getIntersections();
    for (const auto& hit : intersections)
    {
        const osg::NodePath& nodePath = hit.nodePath;
        // 从叶子往根走：优先 Geode / 叶节点，编辑材质时只影响点中的子物体
        for (int i = static_cast<int>(nodePath.size()) - 1; i >= 0; --i)
        {
            osg::Node* node = nodePath[i];
            if (node && node != contentRoot &&
                !node->asCamera() &&
                node->getName() != "_highlight_overlay" &&
                (node->getNodeMask() & ~excludedMask) != 0)
            {
                return node;
            }
        }
    }
    return nullptr;
}

bool PickService::firstWorldPoint(osgUtil::LineSegmentIntersector& intersector,
                                  osg::Vec3d* outPoint)
{
    if (!intersector.containsIntersections())
        return false;

    const osgUtil::LineSegmentIntersector::Intersection& first =
        intersector.getFirstIntersection();
    if (outPoint)
        *outPoint = osg::Vec3d(first.getWorldIntersectPoint());
    return true;
}
