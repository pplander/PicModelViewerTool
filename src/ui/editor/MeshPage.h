#pragma once

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QWidget>

class NodeEditorContext;

// Mesh 页：网格统计、简化、法线重建、对齐与清理。
// 所有破坏性操作都以整棵子树的几何快照入栈，一次撤销完整还原。
class MeshPage : public QWidget
{
    Q_OBJECT

public:
    explicit MeshPage(NodeEditorContext* ctx, QWidget* parent = nullptr);

    // 重新统计编辑目标的顶点/三角面数并刷新可用状态
    void sync();

private:
    void updateMeshUI();
    void updateSimplifyTarget();
    void applySimplify();
    void recomputeNormals();
    void centerModel();
    void groundModel();
    void alignSubtree(bool toCenter);
    void flipNormals();
    void mergeVertices();

    NodeEditorContext* m_ctx;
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
