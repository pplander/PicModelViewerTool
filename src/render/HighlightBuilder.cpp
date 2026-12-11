#include "render/HighlightBuilder.h"

#include <osg/ComputeBoundsVisitor>
#include <osg/Geometry>
#include <osg/LineWidth>
#include <osg/PolygonOffset>
#include <osg/StateSet>

#include <vector>

osg::BoundingBox HighlightBuilder::localBounds(osg::Node* node)
{
    if (!node)
        return osg::BoundingBox();

    osg::ComputeBoundsVisitor cbv;
    cbv.setTraversalMask(~kMask);

    osg::Group* group = node->asGroup();
    if (group)
    {
        for (unsigned int i = 0; i < group->getNumChildren(); ++i)
        {
            osg::Node* child = group->getChild(i);
            if ((child->getNodeMask() & ~kMask) != 0)
                child->accept(cbv);
        }
    }
    else
    {
        node->accept(cbv);
    }

    return cbv.getBoundingBox();
}

osg::Matrix HighlightBuilder::localToScene(osg::Node* node, const osg::Node* sceneRoot)
{
    osg::Matrix worldMat;
    worldMat.makeIdentity();
    if (!node)
        return worldMat;

    std::vector<osg::Transform*> transforms;
    for (osg::Node* cur = node; cur && cur != sceneRoot; )
    {
        osg::Transform* xform = dynamic_cast<osg::Transform*>(cur);
        if (xform)
            transforms.push_back(xform);
        cur = (cur->getNumParents() > 0) ? cur->getParent(0) : nullptr;
    }

    // 按根到节点的顺序应用（收集时是节点到根，需反转）
    for (auto it = transforms.rbegin(); it != transforms.rend(); ++it)
        (*it)->computeLocalToWorldMatrix(worldMat, nullptr);

    return worldMat;
}

osg::Geode* HighlightBuilder::buildBoundingBoxGeode(const osg::BoundingBox& bb)
{
    osg::Geode* geode = new osg::Geode;
    geode->setNodeMask(kMask);

    const float xmin = bb.xMin(), xmax = bb.xMax();
    const float ymin = bb.yMin(), ymax = bb.yMax();
    const float zmin = bb.zMin(), zmax = bb.zMax();

    // 12 条边 = 24 个顶点（GL_LINES）
    osg::ref_ptr<osg::Vec3Array> verts = new osg::Vec3Array;
    // 底面
    verts->push_back(osg::Vec3(xmin,ymin,zmin)); verts->push_back(osg::Vec3(xmax,ymin,zmin));
    verts->push_back(osg::Vec3(xmax,ymin,zmin)); verts->push_back(osg::Vec3(xmax,ymax,zmin));
    verts->push_back(osg::Vec3(xmax,ymax,zmin)); verts->push_back(osg::Vec3(xmin,ymax,zmin));
    verts->push_back(osg::Vec3(xmin,ymax,zmin)); verts->push_back(osg::Vec3(xmin,ymin,zmin));
    // 顶面
    verts->push_back(osg::Vec3(xmin,ymin,zmax)); verts->push_back(osg::Vec3(xmax,ymin,zmax));
    verts->push_back(osg::Vec3(xmax,ymin,zmax)); verts->push_back(osg::Vec3(xmax,ymax,zmax));
    verts->push_back(osg::Vec3(xmax,ymax,zmax)); verts->push_back(osg::Vec3(xmin,ymax,zmax));
    verts->push_back(osg::Vec3(xmin,ymax,zmax)); verts->push_back(osg::Vec3(xmin,ymin,zmax));
    // 竖直棱
    verts->push_back(osg::Vec3(xmin,ymin,zmin)); verts->push_back(osg::Vec3(xmin,ymin,zmax));
    verts->push_back(osg::Vec3(xmax,ymin,zmin)); verts->push_back(osg::Vec3(xmax,ymin,zmax));
    verts->push_back(osg::Vec3(xmax,ymax,zmin)); verts->push_back(osg::Vec3(xmax,ymax,zmax));
    verts->push_back(osg::Vec3(xmin,ymax,zmin)); verts->push_back(osg::Vec3(xmin,ymax,zmax));

    osg::ref_ptr<osg::Vec4Array> colors = new osg::Vec4Array;
    colors->push_back(osg::Vec4(0.3f, 0.6f, 1.0f, 1.0f));  // 蓝色高亮

    osg::ref_ptr<osg::Geometry> geom = new osg::Geometry;
    geom->setVertexArray(verts);
    geom->setColorArray(colors, osg::Array::BIND_OVERALL);
    geom->addPrimitiveSet(new osg::DrawArrays(osg::PrimitiveSet::LINES, 0, 24));
    geom->setUseDisplayList(false);

    geode->addDrawable(geom);

    // 无光照蓝线，始终压在模型表面之上
    osg::StateSet* ss = geode->getOrCreateStateSet();
    ss->setMode(GL_LIGHTING, osg::StateAttribute::OFF);
    ss->setAttributeAndModes(new osg::LineWidth(2.0f), osg::StateAttribute::ON);
    ss->setMode(GL_DEPTH_TEST, osg::StateAttribute::ON);
    osg::PolygonOffset* po = new osg::PolygonOffset(-1.0f, -1.0f);
    ss->setAttributeAndModes(po, osg::StateAttribute::ON);
    ss->setRenderBinDetails(11, "RenderBin");

    return geode;
}
