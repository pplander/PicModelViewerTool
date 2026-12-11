#include "commands/EditCommand.h"

#include <QObject>

#include <osg/Material>

// ============================================================================
// TransformCommand
// ============================================================================

TransformCommand::TransformCommand(osg::MatrixTransform* node, const osg::Matrix& newMatrix,
                                   QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_node(node)
    , m_oldMatrix(node ? node->getMatrix() : osg::Matrix())
    , m_newMatrix(newMatrix)
{
    setText(QObject::tr("Change Transform"));
}

TransformCommand::TransformCommand(osg::MatrixTransform* node, const osg::Matrix& oldMatrix,
                                   const osg::Matrix& newMatrix, QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_node(node)
    , m_oldMatrix(oldMatrix)
    , m_newMatrix(newMatrix)
{
    setText(QObject::tr("Change Transform"));
}

void TransformCommand::undo()
{
    if (m_node.valid())
        m_node->setMatrix(m_oldMatrix);
}

void TransformCommand::redo()
{
    if (m_node.valid())
        m_node->setMatrix(m_newMatrix);
}

// ============================================================================
// PATCommand
// ============================================================================

PATCommand::PATCommand(osg::PositionAttitudeTransform* node,
                       const osg::Vec3& newPos, const osg::Quat& newAtt, const osg::Vec3& newScale,
                       QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_node(node)
    , m_oldPos(node ? node->getPosition() : osg::Vec3d())
    , m_newPos(newPos)
    , m_oldAtt(node ? node->getAttitude() : osg::Quat())
    , m_newAtt(newAtt)
    , m_oldScale(node ? node->getScale() : osg::Vec3d(1.0, 1.0, 1.0))
    , m_newScale(newScale)
{
    setText(QObject::tr("Change Transform"));
}

PATCommand::PATCommand(osg::PositionAttitudeTransform* node,
                       const osg::Vec3& oldPos, const osg::Quat& oldAtt, const osg::Vec3& oldScale,
                       const osg::Vec3& newPos, const osg::Quat& newAtt, const osg::Vec3& newScale,
                       QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_node(node)
    , m_oldPos(oldPos)
    , m_newPos(newPos)
    , m_oldAtt(oldAtt)
    , m_newAtt(newAtt)
    , m_oldScale(oldScale)
    , m_newScale(newScale)
{
    setText(QObject::tr("Change Transform"));
}

void PATCommand::undo()
{
    if (!m_node.valid())
        return;
    m_node->setPosition(m_oldPos);
    m_node->setAttitude(m_oldAtt);
    m_node->setScale(m_oldScale);
}

void PATCommand::redo()
{
    if (!m_node.valid())
        return;
    m_node->setPosition(m_newPos);
    m_node->setAttitude(m_newAtt);
    m_node->setScale(m_newScale);
}

// ============================================================================
// MaterialColorCommand
// ============================================================================

MaterialColorCommand::MaterialColorCommand(osg::Node* node, int component,
                                           const osg::Vec4& oldColor, const osg::Vec4& newColor,
                                           QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_node(node)
    , m_component(component)
    , m_oldColor(oldColor)
    , m_newColor(newColor)
{
    const char* names[] = { "Ambient", "Diffuse", "Specular", "Emission" };
    const int safeComponent = (component >= 0 && component < 4) ? component : 1;
    setText(QObject::tr("Change %1 Color").arg(QObject::tr(names[safeComponent])));
}

void MaterialColorCommand::undo()
{
    applyColor(m_oldColor);
}

void MaterialColorCommand::redo()
{
    applyColor(m_newColor);
}

void MaterialColorCommand::applyColor(const osg::Vec4& color)
{
    if (!m_node.valid())
        return;

    osg::StateSet* ss = m_node->getOrCreateStateSet();
    osg::Material* mat = dynamic_cast<osg::Material*>(ss->getAttribute(osg::StateAttribute::MATERIAL));
    if (!mat)
    {
        mat = new osg::Material;
        ss->setAttributeAndModes(mat, osg::StateAttribute::ON);
    }

    switch (m_component)
    {
    case 0: mat->setAmbient(osg::Material::FRONT_AND_BACK, color); break;
    case 1: mat->setDiffuse(osg::Material::FRONT_AND_BACK, color); break;
    case 2: mat->setSpecular(osg::Material::FRONT_AND_BACK, color); break;
    case 3: mat->setEmission(osg::Material::FRONT_AND_BACK, color); break;
    default: break;
    }
}

// ============================================================================
// TextureCommand
// ============================================================================

TextureCommand::TextureCommand(osg::Node* node, osg::Texture2D* oldTex, osg::Texture2D* newTex,
                               QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_node(node)
    , m_oldTexture(oldTex)
    , m_newTexture(newTex)
{
    setText(newTex ? QObject::tr("Change Texture") : QObject::tr("Remove Texture"));

    // 记录 unit-0 纹理开关的原始状态（无记录时 getTextureMode 返回 INHERIT）
    if (m_node.valid())
    {
        if (osg::StateSet* ss = m_node->getStateSet())
            m_oldMode = ss->getTextureMode(0, GL_TEXTURE_2D);
    }
}

void TextureCommand::undo()
{
    applyTexture(m_oldTexture.get());
}

void TextureCommand::redo()
{
    applyTexture(m_newTexture.get());
}

void TextureCommand::applyTexture(osg::Texture2D* tex)
{
    if (!m_node.valid())
        return;

    // 只读路径：移除操作不应凭空创建 StateSet
    osg::StateSet* ss = m_node->getStateSet();
    if (!ss)
    {
        if (!tex) return;
        ss = m_node->getOrCreateStateSet();
    }

    if (tex)
    {
        if (tex == m_oldTexture.get())
        {
            // 撤销回原贴图：按快照还原开关，不把 OVERRIDE 留给场景
            ss->setTextureAttribute(0, tex);
            if (m_oldMode == osg::StateAttribute::INHERIT)
                ss->removeTextureMode(0, GL_TEXTURE_2D);
            else
                ss->setTextureMode(0, GL_TEXTURE_2D, m_oldMode);
        }
        else
        {
            // 必须带 OVERRIDE：模型子节点/几何体普遍自带 Texture2D，普通 ON
            // 会被子级属性遮蔽，表现为“面板里选了贴图，模型却毫无变化”。
            // 带 OVERRIDE 后该贴图会覆盖整棵子树（子节点显式 PROTECTED 除外）。
            ss->setTextureAttributeAndModes(
                0, tex, osg::StateAttribute::ON | osg::StateAttribute::OVERRIDE);
        }
    }
    else
    {
        ss->removeTextureAttribute(0, osg::StateAttribute::TEXTURE);
        // 同时清理/还原 unit-0 纹理开关，否则残留的 ON/OVERRIDE 会让子节点
        // 继续采样已经移除的贴图
        if (m_oldMode == osg::StateAttribute::INHERIT)
            ss->removeTextureMode(0, GL_TEXTURE_2D);
        else
            ss->setTextureMode(0, GL_TEXTURE_2D, m_oldMode);
    }
}

// ============================================================================
// VisibilityCommand
// ============================================================================

VisibilityCommand::VisibilityCommand(osg::Node* node, bool visible, QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_node(node)
    , m_oldMask(node ? node->getNodeMask() : 0xFFFFFFFFu)
    , m_newMask(visible ? 0xFFFFFFFFu : 0x0u)
{
    setText(visible ? QObject::tr("Show Node") : QObject::tr("Hide Node"));
}

void VisibilityCommand::undo()
{
    if (m_node.valid())
        m_node->setNodeMask(m_oldMask);
}

void VisibilityCommand::redo()
{
    if (m_node.valid())
        m_node->setNodeMask(m_newMask);
}

// ============================================================================
// WrapNodeCommand
// ============================================================================

WrapNodeCommand::WrapNodeCommand(osg::Group* parent, osg::Node* child, QUndoCommand* parentCmd)
    : QUndoCommand(parentCmd)
    , m_parent(parent)
    , m_child(child)
    , m_wrapper(new osg::MatrixTransform)
    , m_index(0)
{
    if (parent && child)
    {
        for (unsigned int i = 0; i < parent->getNumChildren(); ++i)
        {
            if (parent->getChild(i) == child)
            {
                m_index = i;
                break;
            }
        }
        // 把原节点名迁移到包裹节点上
        m_wrapper->setName(child->getName());
        child->setName(std::string());
    }
    setText(QObject::tr("Wrap with Transform"));
}

void WrapNodeCommand::undo()
{
    if (!m_parent.valid() || !m_child.valid() || !m_wrapper.valid())
        return;

    m_child->setName(m_wrapper->getName());
    m_wrapper->setName(std::string());
    m_wrapper->removeChild(m_child.get());
    m_parent->replaceChild(m_wrapper.get(), m_child.get());
}

void WrapNodeCommand::redo()
{
    if (!m_parent.valid() || !m_child.valid() || !m_wrapper.valid())
        return;

    m_wrapper->setName(m_child->getName());
    m_child->setName(std::string());
    m_wrapper->addChild(m_child.get());
    m_parent->replaceChild(m_child.get(), m_wrapper.get());
}

// ============================================================================
// DeleteNodeCommand
// ============================================================================

DeleteNodeCommand::DeleteNodeCommand(osg::Group* parent, osg::Node* child, QUndoCommand* parentCmd)
    : QUndoCommand(parentCmd)
    , m_parent(parent)
    , m_child(child)
    , m_index(0)
{
    if (parent && child)
    {
        for (unsigned int i = 0; i < parent->getNumChildren(); ++i)
        {
            if (parent->getChild(i) == child)
            {
                m_index = i;
                break;
            }
        }
    }
    setText(QObject::tr("Delete Node"));
}

void DeleteNodeCommand::undo()
{
    if (m_parent.valid() && m_child.valid())
        m_parent->insertChild(m_index, m_child.get());
}

void DeleteNodeCommand::redo()
{
    if (m_parent.valid() && m_child.valid())
        m_parent->removeChild(m_child.get());
}

// ============================================================================
// DuplicateNodeCommand
// ============================================================================

DuplicateNodeCommand::DuplicateNodeCommand(osg::Group* parent, osg::Node* clone, QUndoCommand* parentCmd)
    : QUndoCommand(parentCmd)
    , m_parent(parent)
    , m_clone(clone)
{
    setText(QObject::tr("Duplicate Node"));
}

void DuplicateNodeCommand::undo()
{
    if (m_parent.valid() && m_clone.valid())
        m_parent->removeChild(m_clone.get());
}

void DuplicateNodeCommand::redo()
{
    if (m_parent.valid() && m_clone.valid())
        m_parent->addChild(m_clone.get());
}

// ============================================================================
// StateSetCommand
// ============================================================================

namespace {

osg::StateSet* deepClone(osg::StateSet* stateSet)
{
    return stateSet ? static_cast<osg::StateSet*>(stateSet->clone(osg::CopyOp::DEEP_COPY_ALL))
                    : nullptr;
}

} // namespace

StateSetCommand::StateSetCommand(osg::Node* node, osg::StateSet* oldStateSet,
                                 const QString& description, QUndoCommand* parentCmd)
    : QUndoCommand(parentCmd)
    , m_node(node)
    , m_oldStateSet(deepClone(oldStateSet))
{
    setText(description);
}

void StateSetCommand::setNewStateSet(osg::StateSet* newStateSet)
{
    m_newStateSet = deepClone(newStateSet);
}

void StateSetCommand::adoptOldStateSet(osg::StateSet* preCloned)
{
    m_oldStateSet = preCloned;
}

void StateSetCommand::undo()
{
    if (m_node.valid())
        applyStateSet(m_oldStateSet.get());
}

void StateSetCommand::redo()
{
    if (m_node.valid())
        applyStateSet(m_newStateSet.get());
}

void StateSetCommand::applyStateSet(osg::StateSet* ss)
{
    // 直接赋值引用而非再次深拷贝：旧/新 StateSet 在构造、setNewStateSet、
    // adoptOldStateSet 时已完成副本隔离。共享 StateSet 场景下调用方按设计
    // 持有原引用（写时复制保证它不会被就地修改），undo 必须还原为同一
    // 对象才能恢复节点间的共享关系，克隆副本会破坏该语义。
    m_node->setStateSet(ss);
}

// ============================================================================
// TextureWrapFilterCommand
// ============================================================================

TextureWrapFilterCommand::TextureWrapFilterCommand(
    osg::Texture2D* texture,
    osg::Texture::WrapMode oldWrapS, osg::Texture::WrapMode oldWrapT,
    osg::Texture::FilterMode oldMinFilter, osg::Texture::FilterMode oldMagFilter,
    osg::Texture::WrapMode newWrapS, osg::Texture::WrapMode newWrapT,
    osg::Texture::FilterMode newMinFilter, osg::Texture::FilterMode newMagFilter,
    QUndoCommand* parentCmd)
    : QUndoCommand(parentCmd)
    , m_texture(texture)
    , m_oldWrapS(oldWrapS), m_oldWrapT(oldWrapT)
    , m_oldMinFilter(oldMinFilter), m_oldMagFilter(oldMagFilter)
    , m_newWrapS(newWrapS), m_newWrapT(newWrapT)
    , m_newMinFilter(newMinFilter), m_newMagFilter(newMagFilter)
{
    setText(QObject::tr("Change Texture Wrap/Filter"));
}

void TextureWrapFilterCommand::undo()
{
    if (!m_texture.valid())
        return;
    m_texture->setWrap(osg::Texture::WRAP_S, m_oldWrapS);
    m_texture->setWrap(osg::Texture::WRAP_T, m_oldWrapT);
    m_texture->setFilter(osg::Texture::MIN_FILTER, m_oldMinFilter);
    m_texture->setFilter(osg::Texture::MAG_FILTER, m_oldMagFilter);
}

void TextureWrapFilterCommand::redo()
{
    if (!m_texture.valid())
        return;
    m_texture->setWrap(osg::Texture::WRAP_S, m_newWrapS);
    m_texture->setWrap(osg::Texture::WRAP_T, m_newWrapT);
    m_texture->setFilter(osg::Texture::MIN_FILTER, m_newMinFilter);
    m_texture->setFilter(osg::Texture::MAG_FILTER, m_newMagFilter);
}

// ============================================================================
// UVTransformCommand
// ============================================================================

UVTransformCommand::UVTransformCommand(std::vector<GeometryUVSnapshot> snapshots, QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_snapshots(std::move(snapshots))
{
    setText(QObject::tr("Change UV Scale/Offset"));
}

void UVTransformCommand::undo()
{
    applySnapshots(false);
}

void UVTransformCommand::redo()
{
    applySnapshots(true);
}

void UVTransformCommand::applySnapshots(bool useAfter)
{
    for (auto& snapshot : m_snapshots)
    {
        if (!snapshot.geometry.valid())
            continue;
        // 传入 nullptr 即移除 unit-0 坐标（对应“修改前无 UV”的场景）
        snapshot.geometry->setTexCoordArray(0, useAfter ? snapshot.after.get() : snapshot.before.get());
        snapshot.geometry->dirtyDisplayList();
        snapshot.geometry->dirtyBound();
    }
}

// ============================================================================
// SimplifyCommand
// ============================================================================

SimplifyCommand::SimplifyCommand(std::vector<GeodeSnapshot> snapshots, float ratio,
                                 QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_snapshots(std::move(snapshots))
{
    setText(QObject::tr("Simplify Mesh (%1%)").arg(static_cast<int>(ratio * 100)));
}

SimplifyCommand::SimplifyCommand(std::vector<GeodeSnapshot> snapshots, const QString& text,
                                 QUndoCommand* parent)
    : QUndoCommand(parent)
    , m_snapshots(std::move(snapshots))
{
    setText(text);
}

void SimplifyCommand::undo()
{
    for (auto& snapshot : m_snapshots)
    {
        if (!snapshot.geode.valid())
            continue;
        snapshot.geode->removeDrawables(0, snapshot.geode->getNumDrawables());
        for (auto& drawable : snapshot.originals)
            snapshot.geode->addDrawable(drawable.get());
    }
}

void SimplifyCommand::redo()
{
    for (auto& snapshot : m_snapshots)
    {
        if (!snapshot.geode.valid())
            continue;
        snapshot.geode->removeDrawables(0, snapshot.geode->getNumDrawables());
        for (auto& drawable : snapshot.simplified)
            snapshot.geode->addDrawable(drawable.get());
    }
}
