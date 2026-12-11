#pragma once

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QWidget>

#include <osg/Matrix>
#include <osg/Node>
#include <osg/Quat>
#include <osg/Vec3>
#include <osg/Vec3d>

class NodeEditorContext;

// Transform 页：位置 / 旋转 / 缩放编辑。
// valueChanged 就地修改场景图做实时预览（不产生撤销记录），
// 300ms 防抖定时器与 editingFinished 统一提交为一条命令。
class TransformPage : public QWidget
{
    Q_OBJECT

public:
    explicit TransformPage(NodeEditorContext* ctx, QWidget* parent = nullptr);

    // 从当前编辑目标回填控件
    void sync();
    // 提交仍在防抖窗口内的实时预览（切换编辑目标前调用）
    void flushPending();

private:
    osg::Node* getEffectiveTransformNode() const;
    void updateTransformUI();
    void collectTransformValues(osg::Vec3& pos, osg::Quat& rot, osg::Vec3& scale) const;
    void onTransformControlChanged();
    void commitTransformEdit();
    void captureTransformUndoSnapshot();

    NodeEditorContext* m_ctx;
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
};
