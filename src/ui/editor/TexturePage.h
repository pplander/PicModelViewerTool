#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QWidget>

#include "ui/editor/NodeEditorContext.h"

// Texture 页：贴图启用/选择、环绕与过滤、UV 缩放与偏移。
// UV 缩放直接改写 unit-0 TexCoord 数组（缓存一份原始基准），
// 提交值做 no-op 抑制：撤销/重做后缓存失效，重新提交相同值仍生效。
class TexturePage : public QWidget
{
    Q_OBJECT

public:
    explicit TexturePage(NodeEditorContext* ctx, QWidget* parent = nullptr);

    void sync();
    // 撤销/重做可能还原 UV 数组，上次提交值的 no-op 缓存需要失效
    void invalidateAppliedCache();

private:
    void updateTextureUI();
    void applyTextureWrapFilter();
    void applyTextureScale();
    void browseTexture();
    void removeTexture();

    NodeEditorContext* m_ctx;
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
};
