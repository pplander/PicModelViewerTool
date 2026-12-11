#pragma once

#include <QUndoCommand>
#include <QString>

#include <osg/Array>
#include <osg/Geode>
#include <osg/Geometry>
#include <osg/MatrixTransform>
#include <osg/Node>
#include <osg/PositionAttitudeTransform>
#include <osg/StateSet>
#include <osg/Texture2D>
#include <osg/ref_ptr>

#include <vector>

// 场景编辑的撤销/重做命令集合。
// 所有实现放在 EditCommand.cpp，头文件只保留接口，避免每个包含方都重复编译 OSG 相关代码。

// ---------------------------------------------------------------------------
// MatrixTransform 变换
// ---------------------------------------------------------------------------
class TransformCommand : public QUndoCommand
{
public:
    TransformCommand(osg::MatrixTransform* node, const osg::Matrix& newMatrix,
                     QUndoCommand* parent = nullptr);

    // 显式提供修改前矩阵：实时预览已就地改写矩阵时，构造时捕获的"当前值"
    // 已不是真正的旧值，必须由调用方传入预览前快照。
    TransformCommand(osg::MatrixTransform* node, const osg::Matrix& oldMatrix,
                     const osg::Matrix& newMatrix, QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

private:
    osg::observer_ptr<osg::MatrixTransform> m_node;
    osg::Matrix m_oldMatrix;
    osg::Matrix m_newMatrix;
};

// ---------------------------------------------------------------------------
// PositionAttitudeTransform 变换
// ---------------------------------------------------------------------------
class PATCommand : public QUndoCommand
{
public:
    PATCommand(osg::PositionAttitudeTransform* node,
               const osg::Vec3& newPos, const osg::Quat& newAtt, const osg::Vec3& newScale,
               QUndoCommand* parent = nullptr);

    // 显式提供修改前的 pos/att/scale（与 TransformCommand 同理，用于实时预览路径）
    PATCommand(osg::PositionAttitudeTransform* node,
               const osg::Vec3& oldPos, const osg::Quat& oldAtt, const osg::Vec3& oldScale,
               const osg::Vec3& newPos, const osg::Quat& newAtt, const osg::Vec3& newScale,
               QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

private:
    osg::observer_ptr<osg::PositionAttitudeTransform> m_node;
    osg::Vec3d m_oldPos, m_newPos;
    osg::Quat m_oldAtt, m_newAtt;
    osg::Vec3d m_oldScale, m_newScale;
};

// ---------------------------------------------------------------------------
// 材质颜色
// ---------------------------------------------------------------------------
class MaterialColorCommand : public QUndoCommand
{
public:
    // component: 0=ambient, 1=diffuse, 2=specular, 3=emission
    MaterialColorCommand(osg::Node* node, int component,
                         const osg::Vec4& oldColor, const osg::Vec4& newColor,
                         QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

private:
    void applyColor(const osg::Vec4& color);

    osg::observer_ptr<osg::Node> m_node;
    int m_component;
    osg::Vec4 m_oldColor;
    osg::Vec4 m_newColor;
};

// ---------------------------------------------------------------------------
// 贴图替换
// ---------------------------------------------------------------------------
class TextureCommand : public QUndoCommand
{
public:
    TextureCommand(osg::Node* node, osg::Texture2D* oldTex, osg::Texture2D* newTex,
                   QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

private:
    void applyTexture(osg::Texture2D* tex);

    osg::observer_ptr<osg::Node> m_node;
    osg::ref_ptr<osg::Texture2D> m_oldTexture;
    osg::ref_ptr<osg::Texture2D> m_newTexture;
    // unit-0 GL_TEXTURE_2D 的原始开关状态（无记录时为 INHERIT），
    // 撤销时需要精确还原，避免残留 ON/OVERRIDE 改变整棵子树的贴图行为
    osg::StateAttribute::GLModeValue m_oldMode = osg::StateAttribute::INHERIT;
};

// ---------------------------------------------------------------------------
// 节点可见性
// ---------------------------------------------------------------------------
class VisibilityCommand : public QUndoCommand
{
public:
    VisibilityCommand(osg::Node* node, bool visible, QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

private:
    osg::observer_ptr<osg::Node> m_node;
    unsigned int m_oldMask;
    unsigned int m_newMask;
};

// ---------------------------------------------------------------------------
// 用 MatrixTransform 包裹节点
// ---------------------------------------------------------------------------
class WrapNodeCommand : public QUndoCommand
{
public:
    WrapNodeCommand(osg::Group* parent, osg::Node* child, QUndoCommand* parentCmd = nullptr);

    osg::MatrixTransform* getWrapper() const { return m_wrapper.get(); }

    void undo() override;
    void redo() override;

private:
    osg::observer_ptr<osg::Group> m_parent;
    osg::ref_ptr<osg::Node> m_child;
    osg::ref_ptr<osg::MatrixTransform> m_wrapper;
    unsigned int m_index;
};

// ---------------------------------------------------------------------------
// 删除节点
// ---------------------------------------------------------------------------
class DeleteNodeCommand : public QUndoCommand
{
public:
    DeleteNodeCommand(osg::Group* parent, osg::Node* child, QUndoCommand* parentCmd = nullptr);

    void undo() override;
    void redo() override;

private:
    osg::observer_ptr<osg::Group> m_parent;
    osg::ref_ptr<osg::Node> m_child;
    unsigned int m_index;
};

// ---------------------------------------------------------------------------
// 复制节点
// ---------------------------------------------------------------------------
class DuplicateNodeCommand : public QUndoCommand
{
public:
    DuplicateNodeCommand(osg::Group* parent, osg::Node* clone, QUndoCommand* parentCmd = nullptr);

    void undo() override;
    void redo() override;

    osg::Node* getClone() const { return m_clone.get(); }

private:
    osg::observer_ptr<osg::Group> m_parent;
    osg::ref_ptr<osg::Node> m_clone;
};

// ---------------------------------------------------------------------------
// StateSet 快照
// ---------------------------------------------------------------------------
class StateSetCommand : public QUndoCommand
{
public:
    StateSetCommand(osg::Node* node, osg::StateSet* oldStateSet,
                    const QString& description, QUndoCommand* parentCmd = nullptr);

    void setNewStateSet(osg::StateSet* newStateSet);

    // 接管已预先深拷贝的旧 StateSet（实时预览期间已捕获快照，避免二次拷贝）
    void adoptOldStateSet(osg::StateSet* preCloned);

    void undo() override;
    void redo() override;

private:
    void applyStateSet(osg::StateSet* ss);

    osg::observer_ptr<osg::Node> m_node;
    osg::ref_ptr<osg::StateSet> m_oldStateSet;
    osg::ref_ptr<osg::StateSet> m_newStateSet;
};

// ---------------------------------------------------------------------------
// 贴图环绕/过滤模式
// ---------------------------------------------------------------------------
class TextureWrapFilterCommand : public QUndoCommand
{
public:
    TextureWrapFilterCommand(osg::Texture2D* texture,
                             osg::Texture::WrapMode oldWrapS, osg::Texture::WrapMode oldWrapT,
                             osg::Texture::FilterMode oldMinFilter, osg::Texture::FilterMode oldMagFilter,
                             osg::Texture::WrapMode newWrapS, osg::Texture::WrapMode newWrapT,
                             osg::Texture::FilterMode newMinFilter, osg::Texture::FilterMode newMagFilter,
                             QUndoCommand* parentCmd = nullptr);

    void undo() override;
    void redo() override;

private:
    osg::observer_ptr<osg::Texture2D> m_texture;
    osg::Texture::WrapMode m_oldWrapS, m_oldWrapT;
    osg::Texture::FilterMode m_oldMinFilter, m_oldMagFilter;
    osg::Texture::WrapMode m_newWrapS, m_newWrapT;
    osg::Texture::FilterMode m_newMinFilter, m_newMagFilter;
};

// ---------------------------------------------------------------------------
// UV 缩放/偏移（unit-0 TexCoord 数组整体重建，可撤销）
// ---------------------------------------------------------------------------
class UVTransformCommand : public QUndoCommand
{
public:
    struct GeometryUVSnapshot
    {
        osg::observer_ptr<osg::Geometry> geometry;
        osg::ref_ptr<osg::Array> before;  // 修改前的 unit-0 数组（可为空）
        osg::ref_ptr<osg::Array> after;   // 修改后的 unit-0 数组（可为空）
    };

    UVTransformCommand(std::vector<GeometryUVSnapshot> snapshots, QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

private:
    void applySnapshots(bool useAfter);

    std::vector<GeometryUVSnapshot> m_snapshots;
};

// ---------------------------------------------------------------------------
// 网格简化 / 重建（按 Geode 快照替换 drawable）
// ---------------------------------------------------------------------------
class SimplifyCommand : public QUndoCommand
{
public:
    struct GeodeSnapshot
    {
        osg::observer_ptr<osg::Geode> geode;
        std::vector<osg::ref_ptr<osg::Drawable>> originals;
        std::vector<osg::ref_ptr<osg::Drawable>> simplified;
    };

    SimplifyCommand(std::vector<GeodeSnapshot> snapshots, float ratio,
                    QUndoCommand* parent = nullptr);

    // 通用重载：由调用方提供命令文本（如“Recompute Normals”）
    SimplifyCommand(std::vector<GeodeSnapshot> snapshots, const QString& text,
                    QUndoCommand* parent = nullptr);

    void undo() override;
    void redo() override;

private:
    std::vector<GeodeSnapshot> m_snapshots;
};
