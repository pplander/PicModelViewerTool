#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QTimer>
#include <QWidget>

#include <map>
#include <vector>

#include <osg/Node>
#include <osg/StateSet>
#include <osg/Vec4>
#include <osg/observer_ptr>

class MaterialPreviewWidget;
class NodeEditorContext;

// Material 页：预设、颜色分量、透明度/混合、渲染选项。
// 修改走实时预览 + 防抖提交，提交时把整棵子树的旧 StateSet 快照压栈，
// 一次撤销即可完整还原。
class MaterialPage : public QWidget
{
    Q_OBJECT

public:
    explicit MaterialPage(NodeEditorContext* ctx, QWidget* parent = nullptr);

    void sync();
    void flushPending();

private:
    void updateMaterialUI();
    // 绘制模式下拉框只是 3D 视图 DisplayMode 的镜像，这里负责把它拉回同步
    void syncPolygonModeCombo();
    void onMaterialControlChanged();
    void applyMaterialChanges(osg::Node* node, osg::StateSet* ss);
    void commitMaterialEdit();
    void captureMaterialUndoSnapshot();
    std::vector<osg::Node*> materialTargets() const;
    // 多节点共享同一 StateSet 时先写时复制，避免“改一个牵连一片”
    osg::StateSet* detachMaterialStateSet(osg::Node* node,
                                          const std::map<osg::StateSet*, int>& shareCount);
    void applyPreset(const QString& presetName);
    void onMaterialColorClicked(int component);
    void setButtonColor(QPushButton* btn, const osg::Vec4& color);
    void syncMaterialPreview();

    NodeEditorContext* m_ctx;
    QScrollArea* m_materialScroll;
    MaterialPreviewWidget* m_materialPreview = nullptr;

    // Presets group
    QComboBox* m_presetCombo;

    // Apply scope: 材质作用范围（仅此节点 / 整个子树）
    QComboBox* m_materialScopeCombo = nullptr;

    // Material Properties group
    QCheckBox* m_materialEnabled;
    QComboBox* m_colorModeCombo;
    QPushButton* m_ambientColorBtn;
    QPushButton* m_diffuseColorBtn;
    QPushButton* m_specularColorBtn;
    QPushButton* m_emissionColorBtn;
    QDoubleSpinBox* m_shininessSpin;
    QSlider* m_alphaSlider;
    QDoubleSpinBox* m_alphaSpin;

    // Transparency group
    QComboBox* m_blendModeCombo;
    QCheckBox* m_depthWriteCheck;

    // Rendering Options group
    QComboBox* m_cullFaceCombo;
    QComboBox* m_shadeModelCombo;
    QComboBox* m_polygonModeCombo;
    QDoubleSpinBox* m_lineWidthSpin;
    QDoubleSpinBox* m_pointSizeSpin;
    QDoubleSpinBox* m_polyOffsetFactor;
    QDoubleSpinBox* m_polyOffsetUnits;

    bool m_updatingMaterial = false;
    // 实时预览的待提交状态与预览前快照
    bool m_materialPreviewDirty = false;
    QTimer* m_materialPreviewTimer = nullptr;
    struct MaterialUndoEntry
    {
        osg::observer_ptr<osg::Node> node;
        osg::ref_ptr<osg::StateSet> oldSS;
    };
    std::vector<MaterialUndoEntry> m_materialUndoEntries;
};
