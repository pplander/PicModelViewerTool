#pragma once

#include <QDockWidget>
#include <QTabWidget>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QCheckBox>
#include <QComboBox>
#include <QPushButton>
#include <QLabel>
#include <QLineEdit>
#include <QSlider>
#include <QScrollArea>
#include <QUndoStack>
#include <QTimer>

#include <osg/Node>
#include <osg/Matrix>
#include <osg/MatrixTransform>
#include <osg/PositionAttitudeTransform>
#include <osg/Quat>
#include <osg/StateSet>
#include <osg/Material>
#include <osg/Texture2D>

#include <map>
#include <vector>

class OSGWidget;
class MaterialPreviewWidget;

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
    QWidget* createTransformTab();
    QWidget* createMaterialTab();
    QWidget* createTextureTab();
    QWidget* createSceneTab();
    QWidget* createMeshTab();

    // Transform tab helpers
    osg::Node* getEffectiveTransformNode() const;
    void updateTransformUI();
    void collectTransformValues(osg::Vec3& pos, osg::Quat& rot, osg::Vec3& scale) const;
    void onTransformControlChanged();
    void commitTransformEdit();
    void captureTransformUndoSnapshot();

    // Material tab helpers
    void updateMaterialUI();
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

    // Texture tab helpers
    void updateTextureUI();
    void applyTextureWrapFilter();
    void applyTextureScale();
    void browseTexture();
    void removeTexture();

    // Scene tab helpers
    void syncSceneUI();
    void setLightColorButton(QPushButton* btn, const QColor& color);

    // Mesh tab helpers
    void updateMeshUI();
    void updateSimplifyTarget();
    void applySimplify();
    void recomputeNormals();
    void centerModel();
    void groundModel();
    void alignSubtree(bool toCenter);
    void flipNormals();
    void mergeVertices();

    // Returns the node to operate on: the explicitly selected node when one
    // exists, otherwise falls back to the loaded scene root so node-level
    // editing remains usable without an explicit selection.
    osg::Node* effectiveNode() const;

    // 撤销/重做后校正编辑目标：自动包裹的 MatrixTransform 被撤销后会脱离
    // 场景图，此时回退到其包裹的原始节点，避免继续编辑孤立节点。
    void resyncNodeAfterUndo();

    // 切换编辑目标前提交未决的实时预览修改
    void flushPendingEdits();
    void updateTargetLabel();

    // Node operations
    // (handled in MainWindow via lambdas)

    OSGWidget* m_osgWidget;
    QUndoStack* m_undoStack;
    osg::observer_ptr<osg::Node> m_currentNode;
    // 自动包裹 MatrixTransform 前的原始节点（撤销后回退编辑目标用）
    osg::observer_ptr<osg::Node> m_wrapUndoTarget;

    QTabWidget* m_tabWidget;
    // 编辑目标标签：始终显示当前编辑对象，避免未选中时误操作整个场景
    QLabel* m_targetLabel = nullptr;

    // --- Transform Tab ---
    QScrollArea* m_transformScroll;
    QWidget* m_transformContent;
    QLabel* m_transformUnsupportedLabel;
    QDoubleSpinBox* m_posX, *m_posY, *m_posZ;
    QDoubleSpinBox* m_rotH, *m_rotP, *m_rotR;
    QDoubleSpinBox* m_scaleX, *m_scaleY, *m_scaleZ;
    QCheckBox* m_uniformScale;
    QPushButton* m_resetTransformBtn;
    bool m_updatingTransform = false;
    // 实时预览的待提交状态与预览前快照
    bool m_transformPreviewDirty = false;
    QTimer* m_transformPreviewTimer = nullptr;
    bool m_transformUndoCaptured = false;
    bool m_transformUndoIsPAT = false;
    osg::Matrix m_transformUndoMatrix;
    osg::Vec3d m_transformUndoPos, m_transformUndoScale;
    osg::Quat m_transformUndoAtt;

    // --- Material Tab ---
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

    // --- Texture Tab ---
    QScrollArea* m_textureScroll;
    QCheckBox* m_textureEnabled;
    QLineEdit* m_texturePathEdit;
    QPushButton* m_textureBrowseBtn;
    QLabel* m_texturePreview;
    QComboBox* m_wrapSCombo;
    QComboBox* m_wrapTCombo;
    QComboBox* m_filterCombo;
    QDoubleSpinBox* m_textureScaleU;
    QDoubleSpinBox* m_textureScaleV;
    QDoubleSpinBox* m_textureOffsetU;
    QDoubleSpinBox* m_textureOffsetV;
    QLabel* m_uvScaleHint;
    QPushButton* m_removeTextureBtn;
    bool m_updatingTexture = false;
    // 上次成功提交的 UV 缩放/偏移值（值未变时回车不再产生空命令）
    double m_uvAppliedSU = 1.0, m_uvAppliedSV = 1.0;
    double m_uvAppliedOU = 0.0, m_uvAppliedOV = 0.0;
    bool m_uvAppliedValid = false;

    // --- Scene Tab ---
    QCheckBox* m_lightEnabledCheck;
    QCheckBox* m_sceneTwoSidedCheck;
    QPushButton* m_lightAmbientBtn;
    QPushButton* m_lightDiffuseBtn;
    QPushButton* m_lightSpecularBtn;
    QDoubleSpinBox* m_lightPosX;
    QDoubleSpinBox* m_lightPosY;
    QDoubleSpinBox* m_lightPosZ;
    QPushButton* m_bgColorBtn;
    bool m_updatingScene = false;

    // --- Mesh Tab ---
    QLabel* m_meshStatsLabel;
    QLabel* m_simplifyTargetLabel;
    QSlider* m_simplifyRatioSlider;
    QSpinBox* m_simplifyRatioSpin;
    QPushButton* m_simplifyApplyBtn;
    QCheckBox* m_recomputeNormalsCheck;
    QDoubleSpinBox* m_creaseAngleSpin = nullptr;
    QPushButton* m_recomputeNormalsBtn;
    QPushButton* m_centerModelBtn;
    QPushButton* m_groundModelBtn;
    QPushButton* m_flipNormalsBtn;
    QPushButton* m_mergeVerticesBtn;
    unsigned m_currentVertices = 0;
    unsigned m_currentTriangles = 0;
};
