#pragma once

#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QWidget>

class NodeEditorContext;

// Scene 页：场景级渲染状态（光照开关、双面光照、光源颜色与位置、背景色）。
// 与节点无关，因此始终可用；改动直接写回 OSGWidget，不进撤销栈。
class SceneOptionsPage : public QWidget
{
    Q_OBJECT

public:
    explicit SceneOptionsPage(NodeEditorContext* ctx, QWidget* parent = nullptr);

    // 从视图当前状态回填控件
    void sync();

private:
    void setLightColorButton(QPushButton* btn, const QColor& color);

    NodeEditorContext* m_ctx;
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
};
