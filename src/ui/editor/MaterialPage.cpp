#include "ui/editor/MaterialPage.h"
#include "ui/editor/NodeEditorContext.h"
#include "render/OSGWidget.h"
#include "commands/EditCommand.h"
#include "ui/MaterialPreviewWidget.h"

#include <QCoreApplication>
#include <QLabel>

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGroupBox>
#include <QFormLayout>
#include <QFileDialog>
#include <QMessageBox>
#include <QColorDialog>
#include <QPixmap>
#include <QImage>
#include <QGridLayout>
#include <QTemporaryDir>
#include <QScrollArea>
#include <QSpacerItem>
#include <QHash>

#include <osg/MatrixTransform>
#include <osg/PositionAttitudeTransform>
#include <osg/Geode>
#include <osg/Geometry>
#include <osg/TexEnv>
#include <osg/TexMat>
#include <osg/BoundingBox>
#include <functional>
#include <osgDB/ReadFile>
#include <osgDB/FileUtils>
#include <osg/PolygonMode>
#include <osg/PolygonOffset>
#include <osg/BlendFunc>
#include <osg/CullFace>
#include <osg/Point>
#include <osg/Depth>
#include <osg/ShadeModel>
#include <osg/LineWidth>
#include <osg/PolygonOffset>
#include <osgUtil/Simplifier>
#include <osgUtil/SmoothingVisitor>
#include <osg/NodeVisitor>
#include <osg/PrimitiveSet>
#include <cmath>
#include <map>
#include <tuple>

// Material 页：预设、颜色分量、透明度/混合与渲染选项。

// 前向声明：命名空间 helper 定义在文件后部，先于其定义调用的函数需要可见声明
namespace {
std::map<osg::StateSet*, int> countSceneStateSetShares(osg::Node* sceneRoot);
bool stateSetsMaterialEqual(osg::StateSet* a, osg::StateSet* b);
// 绘制模式镜像：Material 页的 Polygon Mode 与视图的 DisplayMode 双向映射
OSGWidget::DisplayMode displayModeForPolygonMode(int polygonMode);
int polygonModeForDisplayMode(OSGWidget::DisplayMode mode);

// 材质预设：Apply Preset 下拉框与「当前材质等于哪个预设」的判定共用一张表
struct MaterialPreset
{
    osg::Vec4 ambient, diffuse, specular, emission;
    float shininess;
    float alpha;
    int blendMode;
};
const QHash<QString, MaterialPreset>& materialPresets();
// 材质当前取值命中的预设名；未命中返回空串
QString presetNameFor(const osg::Material* mat);
}

// ============================================================================
// Material Page
// ============================================================================

MaterialPage::MaterialPage(NodeEditorContext* ctx, QWidget* parent)
    : QWidget(parent)
    , m_ctx(ctx)
{
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    m_materialScroll = new QScrollArea;
    m_materialScroll->setWidgetResizable(true);
    m_materialScroll->setFrameShape(QFrame::NoFrame);
    QWidget* content = new QWidget;
    QVBoxLayout* contentLayout = new QVBoxLayout(content);
    contentLayout->setContentsMargins(4, 4, 4, 4);
    contentLayout->setSpacing(6);

    // ============================================================
    // Group 0: Material Preview
    // ============================================================
    // 实时预览球：拖动旋转，直观反映漫反射/高光/自发光/透明度/双面设置。
    m_materialPreview = new MaterialPreviewWidget(content);
    m_materialPreview->setObjectName(QStringLiteral("materialPreview"));
    contentLayout->addWidget(m_materialPreview);

    // ============================================================
    // Group 1: Material Presets
    // ============================================================
    QGroupBox* presetGroup = new QGroupBox(QCoreApplication::translate("NodeEditorDock", "Material Presets"));
    QFormLayout* presetForm = new QFormLayout(presetGroup);
    presetForm->setContentsMargins(4, 4, 4, 4);

    m_presetCombo = new QComboBox;
    m_presetCombo->setObjectName(QStringLiteral("comboMaterialPreset"));
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "None"), QString());
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Gold"), "Gold");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Silver"), "Silver");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Copper"), "Copper");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Bronze"), "Bronze");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Chrome"), "Chrome");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Ruby"), "Ruby");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Emerald"), "Emerald");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Jade"), "Jade");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Glass"), "Glass");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Plastic Red"), "PlasticRed");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Plastic Green"), "PlasticGreen");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Plastic Blue"), "PlasticBlue");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Plastic White"), "PlasticWhite");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Rubber Black"), "RubberBlack");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Rubber Red"), "RubberRed");
    m_presetCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Ceramic"), "Ceramic");
    presetForm->addRow(QCoreApplication::translate("NodeEditorDock", "Preset"), m_presetCombo);
    contentLayout->addWidget(presetGroup);

    // ============================================================
    // Group 1.5: Apply Scope
    // ============================================================
    // 材质作用范围：仅此节点 / 整个子树（子树模式下对共享 StateSet 写时复制）
    QGroupBox* scopeGroup = new QGroupBox(QCoreApplication::translate("NodeEditorDock", "Scope"));
    QFormLayout* scopeForm = new QFormLayout(scopeGroup);
    scopeForm->setContentsMargins(4, 4, 4, 4);
    m_materialScopeCombo = new QComboBox;
    m_materialScopeCombo->setObjectName(QStringLiteral("comboMaterialScope"));
    m_materialScopeCombo->addItem(QCoreApplication::translate("NodeEditorDock", "This Node Only"), 0);
    m_materialScopeCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Entire Subtree"), 1);
    scopeForm->addRow(QCoreApplication::translate("NodeEditorDock", "Apply To"), m_materialScopeCombo);
    contentLayout->addWidget(scopeGroup);

    // ============================================================
    // Group 2: Material Properties
    // ============================================================
    QGroupBox* propGroup = new QGroupBox(QCoreApplication::translate("NodeEditorDock", "Material Properties"));
    QFormLayout* propForm = new QFormLayout(propGroup);
    propForm->setContentsMargins(4, 4, 4, 4);

    m_materialEnabled = new QCheckBox(QCoreApplication::translate("NodeEditorDock", "Enable Material"));
    m_materialEnabled->setObjectName(QStringLiteral("chkMaterialEnabled"));
    propForm->addRow(m_materialEnabled);

    m_colorModeCombo = new QComboBox;
    m_colorModeCombo->setObjectName(QStringLiteral("comboColorMode"));
    m_colorModeCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Ambient and Diffuse"), static_cast<int>(osg::Material::AMBIENT_AND_DIFFUSE));
    m_colorModeCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Off"), static_cast<int>(osg::Material::OFF));
    m_colorModeCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Emission"), static_cast<int>(osg::Material::EMISSION));
    m_colorModeCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Ambient"), static_cast<int>(osg::Material::AMBIENT));
    m_colorModeCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Diffuse"), static_cast<int>(osg::Material::DIFFUSE));
    m_colorModeCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Specular"), static_cast<int>(osg::Material::SPECULAR));
    propForm->addRow(QCoreApplication::translate("NodeEditorDock", "Color Mode"), m_colorModeCombo);

    m_ambientColorBtn = new QPushButton(QCoreApplication::translate("NodeEditorDock", "Click to Pick"));
    m_ambientColorBtn->setObjectName(QStringLiteral("btnAmbientColor"));
    m_ambientColorBtn->setMinimumHeight(26);
    propForm->addRow(QCoreApplication::translate("NodeEditorDock", "Ambient"), m_ambientColorBtn);

    m_diffuseColorBtn = new QPushButton(QCoreApplication::translate("NodeEditorDock", "Click to Pick"));
    m_diffuseColorBtn->setObjectName(QStringLiteral("btnDiffuseColor"));
    m_diffuseColorBtn->setMinimumHeight(26);
    propForm->addRow(QCoreApplication::translate("NodeEditorDock", "Diffuse"), m_diffuseColorBtn);

    m_specularColorBtn = new QPushButton(QCoreApplication::translate("NodeEditorDock", "Click to Pick"));
    m_specularColorBtn->setObjectName(QStringLiteral("btnSpecularColor"));
    m_specularColorBtn->setMinimumHeight(26);
    propForm->addRow(QCoreApplication::translate("NodeEditorDock", "Specular"), m_specularColorBtn);

    m_emissionColorBtn = new QPushButton(QCoreApplication::translate("NodeEditorDock", "Click to Pick"));
    m_emissionColorBtn->setObjectName(QStringLiteral("btnEmissionColor"));
    m_emissionColorBtn->setMinimumHeight(26);
    propForm->addRow(QCoreApplication::translate("NodeEditorDock", "Emission"), m_emissionColorBtn);

    m_shininessSpin = new QDoubleSpinBox;
    m_shininessSpin->setObjectName(QStringLiteral("spinShininess"));
    m_shininessSpin->setRange(0, 128);
    m_shininessSpin->setDecimals(1);
    m_shininessSpin->setSingleStep(1);
    propForm->addRow(QCoreApplication::translate("NodeEditorDock", "Shininess"), m_shininessSpin);

    auto alphaLayout = new QHBoxLayout;
    m_alphaSlider = new QSlider(Qt::Horizontal);
    m_alphaSlider->setObjectName(QStringLiteral("sliderAlpha"));
    m_alphaSlider->setRange(0, 100);
    m_alphaSpin = new QDoubleSpinBox;
    m_alphaSpin->setObjectName(QStringLiteral("spinAlpha"));
    m_alphaSpin->setRange(0, 1);
    m_alphaSpin->setDecimals(2);
    m_alphaSpin->setSingleStep(0.01);
    m_alphaSpin->setMinimumWidth(60);
    alphaLayout->addWidget(m_alphaSlider, 1);
    alphaLayout->addWidget(m_alphaSpin);
    propForm->addRow(QCoreApplication::translate("NodeEditorDock", "Alpha"), alphaLayout);

    contentLayout->addWidget(propGroup);

    // ============================================================
    // Group 3: Transparency
    // ============================================================
    QGroupBox* transGroup = new QGroupBox(QCoreApplication::translate("NodeEditorDock", "Transparency"));
    QFormLayout* transForm = new QFormLayout(transGroup);
    transForm->setContentsMargins(4, 4, 4, 4);

    m_blendModeCombo = new QComboBox;
    m_blendModeCombo->setObjectName(QStringLiteral("comboBlendMode"));
    m_blendModeCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Off"), 0);
    m_blendModeCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Standard Alpha"), 1);
    m_blendModeCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Additive"), 2);
    transForm->addRow(QCoreApplication::translate("NodeEditorDock", "Blend Mode"), m_blendModeCombo);

    m_depthWriteCheck = new QCheckBox(QCoreApplication::translate("NodeEditorDock", "Depth Write"));
    m_depthWriteCheck->setObjectName(QStringLiteral("chkDepthWrite"));
    m_depthWriteCheck->setChecked(true);
    transForm->addRow(m_depthWriteCheck);

    contentLayout->addWidget(transGroup);

    // ============================================================
    // Group 4: Rendering Options
    // ============================================================
    QGroupBox* renderGroup = new QGroupBox(QCoreApplication::translate("NodeEditorDock", "Rendering Options"));
    QFormLayout* renderForm = new QFormLayout(renderGroup);
    renderForm->setContentsMargins(4, 4, 4, 4);

    m_cullFaceCombo = new QComboBox;
    m_cullFaceCombo->setObjectName(QStringLiteral("comboCullFace"));
    m_cullFaceCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Back"), static_cast<int>(osg::CullFace::BACK));
    m_cullFaceCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Off (Two-Sided)"), -1);
    m_cullFaceCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Front"), static_cast<int>(osg::CullFace::FRONT));
    m_cullFaceCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Front and Back"), static_cast<int>(osg::CullFace::FRONT_AND_BACK));
    renderForm->addRow(QCoreApplication::translate("NodeEditorDock", "Cull Face"), m_cullFaceCombo);

    m_shadeModelCombo = new QComboBox;
    m_shadeModelCombo->setObjectName(QStringLiteral("comboShadeModel"));
    m_shadeModelCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Smooth"), static_cast<int>(osg::ShadeModel::SMOOTH));
    m_shadeModelCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Flat"), static_cast<int>(osg::ShadeModel::FLAT));
    renderForm->addRow(QCoreApplication::translate("NodeEditorDock", "Shade Model"), m_shadeModelCombo);

    m_polygonModeCombo = new QComboBox;
    m_polygonModeCombo->setObjectName(QStringLiteral("comboPolygonMode"));
    m_polygonModeCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Fill"), static_cast<int>(osg::PolygonMode::FILL));
    m_polygonModeCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Wireframe"), static_cast<int>(osg::PolygonMode::LINE));
    m_polygonModeCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Point"), static_cast<int>(osg::PolygonMode::POINT));
    renderForm->addRow(QCoreApplication::translate("NodeEditorDock", "Polygon Mode"), m_polygonModeCombo);

    m_lineWidthSpin = new QDoubleSpinBox;
    m_lineWidthSpin->setObjectName(QStringLiteral("spinLineWidth"));
    m_lineWidthSpin->setRange(1.0, 10.0);
    m_lineWidthSpin->setDecimals(1);
    m_lineWidthSpin->setSingleStep(0.5);
    m_lineWidthSpin->setValue(1.0);
    renderForm->addRow(QCoreApplication::translate("NodeEditorDock", "Line Width"), m_lineWidthSpin);

    m_pointSizeSpin = new QDoubleSpinBox;
    m_pointSizeSpin->setObjectName(QStringLiteral("spinPointSize"));
    m_pointSizeSpin->setRange(1.0, 20.0);
    m_pointSizeSpin->setDecimals(1);
    m_pointSizeSpin->setSingleStep(0.5);
    m_pointSizeSpin->setValue(1.0);
    renderForm->addRow(QCoreApplication::translate("NodeEditorDock", "Point Size"), m_pointSizeSpin);

    auto polyOffLayout = new QHBoxLayout;
    m_polyOffsetFactor = new QDoubleSpinBox;
    m_polyOffsetFactor->setObjectName(QStringLiteral("spinPolyOffsetFactor"));
    m_polyOffsetFactor->setRange(-100, 100);
    m_polyOffsetFactor->setDecimals(1);
    m_polyOffsetFactor->setSingleStep(1.0);
    m_polyOffsetFactor->setValue(0.0);
    m_polyOffsetUnits = new QDoubleSpinBox;
    m_polyOffsetUnits->setObjectName(QStringLiteral("spinPolyOffsetUnits"));
    m_polyOffsetUnits->setRange(-100, 100);
    m_polyOffsetUnits->setDecimals(1);
    m_polyOffsetUnits->setSingleStep(1.0);
    m_polyOffsetUnits->setValue(0.0);
    polyOffLayout->addWidget(new QLabel(QCoreApplication::translate("NodeEditorDock", "F:")));
    polyOffLayout->addWidget(m_polyOffsetFactor);
    polyOffLayout->addWidget(new QLabel(QCoreApplication::translate("NodeEditorDock", "U:")));
    polyOffLayout->addWidget(m_polyOffsetUnits);
    renderForm->addRow(QCoreApplication::translate("NodeEditorDock", "Polygon Offset"), polyOffLayout);

    contentLayout->addWidget(renderGroup);

    contentLayout->addStretch();

    m_materialScroll->setWidget(content);
    layout->addWidget(m_materialScroll);

    // ============================================================
    // Connections
    // ============================================================

    // Preset
    connect(m_presetCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        if (m_updatingMaterial || !m_ctx->hasTarget()) return;
        QString preset = m_presetCombo->currentData().toString();
        if (!preset.isEmpty())
            applyPreset(preset);
    });

    // Scope switch: 先提交未决预览再切换，不直接修改任何内容
    connect(m_materialScopeCombo, QOverload<int>::of(&QComboBox::activated), this,
            [this]() { commitMaterialEdit(); });

    // 实时预览：valueChanged/activated/toggled 就地修改（无撤销记录），
    // 300ms 防抖定时器统一提交；editingFinished 立即提交。
    connect(m_materialEnabled, &QCheckBox::toggled, this, [this](bool) {
        if (!m_updatingMaterial) onMaterialControlChanged();
    });
    connect(m_colorModeCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        if (!m_updatingMaterial) onMaterialControlChanged();
    });
    connect(m_shininessSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double) { if (!m_updatingMaterial) onMaterialControlChanged(); });
    connect(m_shininessSpin, &QDoubleSpinBox::editingFinished, this,
            &MaterialPage::commitMaterialEdit);

    // Alpha（滑块/输入框双向同步 + 实时预览）
    connect(m_alphaSlider, &QSlider::valueChanged, this, [this](int v) {
        if (m_updatingMaterial) return;
        m_updatingMaterial = true;
        m_alphaSpin->setValue(v / 100.0);
        m_updatingMaterial = false;
        onMaterialControlChanged();
    });
    connect(m_alphaSlider, &QSlider::sliderReleased, this,
            &MaterialPage::commitMaterialEdit);
    connect(m_alphaSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this, [this](double v) {
        if (m_updatingMaterial) return;
        m_updatingMaterial = true;
        m_alphaSlider->setValue(static_cast<int>(v * 100));
        m_updatingMaterial = false;
        onMaterialControlChanged();
    });
    connect(m_alphaSpin, &QDoubleSpinBox::editingFinished, this,
            &MaterialPage::commitMaterialEdit);

    connect(m_blendModeCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        if (!m_updatingMaterial) onMaterialControlChanged();
    });
    connect(m_depthWriteCheck, &QCheckBox::toggled, this, [this](bool) {
        if (!m_updatingMaterial) onMaterialControlChanged();
    });
    connect(m_cullFaceCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        if (!m_updatingMaterial) onMaterialControlChanged();
    });
    connect(m_shadeModelCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        if (!m_updatingMaterial) onMaterialControlChanged();
    });
    connect(m_polygonModeCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        // 绘制模式是视图级全局状态（工具栏菜单 / W 键共用），节点级 PolygonMode
        // 写进 StateSet 会反过来锁死工具栏的实体/线框切换，所以这里只驱动视图。
        if (m_updatingMaterial || !m_ctx->view) return;
        m_ctx->view->setDisplayMode(
            displayModeForPolygonMode(m_polygonModeCombo->currentData().toInt()));
    });
    if (m_ctx->view)
    {
        // 反向同步：工具栏菜单或 W 键切换绘制模式时，下拉框跟着刷新
        connect(m_ctx->view, &OSGWidget::displayModeChanged, this,
                [this](OSGWidget::DisplayMode) { syncPolygonModeCombo(); });
    }
    connect(m_lineWidthSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double) { if (!m_updatingMaterial) onMaterialControlChanged(); });
    connect(m_lineWidthSpin, &QDoubleSpinBox::editingFinished, this,
            &MaterialPage::commitMaterialEdit);
    connect(m_pointSizeSpin, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double) { if (!m_updatingMaterial) onMaterialControlChanged(); });
    connect(m_pointSizeSpin, &QDoubleSpinBox::editingFinished, this,
            &MaterialPage::commitMaterialEdit);
    connect(m_polyOffsetFactor, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double) { if (!m_updatingMaterial) onMaterialControlChanged(); });
    connect(m_polyOffsetFactor, &QDoubleSpinBox::editingFinished, this,
            &MaterialPage::commitMaterialEdit);
    connect(m_polyOffsetUnits, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double) { if (!m_updatingMaterial) onMaterialControlChanged(); });
    connect(m_polyOffsetUnits, &QDoubleSpinBox::editingFinished, this,
            &MaterialPage::commitMaterialEdit);

    // Color buttons
    connect(m_ambientColorBtn, &QPushButton::clicked, this, [this]() { onMaterialColorClicked(0); });
    connect(m_diffuseColorBtn, &QPushButton::clicked, this, [this]() { onMaterialColorClicked(1); });
    connect(m_specularColorBtn, &QPushButton::clicked, this, [this]() { onMaterialColorClicked(2); });
    connect(m_emissionColorBtn, &QPushButton::clicked, this, [this]() { onMaterialColorClicked(3); });

    // 实时预览的防抖提交定时器：300ms 内的连续修改合并为一条撤销命令
    m_materialPreviewTimer = new QTimer(this);
    m_materialPreviewTimer->setSingleShot(true);
    m_materialPreviewTimer->setInterval(300);
    connect(m_materialPreviewTimer, &QTimer::timeout, this, &MaterialPage::commitMaterialEdit);
}

void MaterialPage::updateMaterialUI()
{
    osg::Node* node = m_ctx->effectiveNode();
    if (!node) return;

    m_updatingMaterial = true;

    // 只读路径：不调用 getOrCreateStateSet，避免仅为刷新 UI 就凭空创建 StateSet
    osg::StateSet* ss = node->getStateSet();
    if (!ss)
    {
        // 无 StateSet：全部显示默认值
        m_materialEnabled->setChecked(false);
        m_presetCombo->setCurrentIndex(0);
        setButtonColor(m_ambientColorBtn, osg::Vec4(0.2f, 0.2f, 0.2f, 1.0f));
        setButtonColor(m_diffuseColorBtn, osg::Vec4(0.8f, 0.8f, 0.8f, 1.0f));
        setButtonColor(m_specularColorBtn, osg::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
        setButtonColor(m_emissionColorBtn, osg::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
        m_shininessSpin->setValue(0);
        m_alphaSlider->setValue(100);
        m_alphaSpin->setValue(1.0);
        m_colorModeCombo->setCurrentIndex(0);
        m_blendModeCombo->setCurrentIndex(0);
        m_depthWriteCheck->setChecked(true);
        m_cullFaceCombo->setCurrentIndex(0);
        m_shadeModelCombo->setCurrentIndex(0);
        syncPolygonModeCombo();
        m_lineWidthSpin->setValue(1.0);
        m_pointSizeSpin->setValue(1.0);
        m_polyOffsetFactor->setValue(0.0);
        m_polyOffsetUnits->setValue(0.0);
        m_updatingMaterial = false;
        syncMaterialPreview();
        return;
    }

    osg::Material* mat = dynamic_cast<osg::Material*>(ss->getAttribute(osg::StateAttribute::MATERIAL));

    m_materialEnabled->setChecked(mat != nullptr);

    // 预设下拉框反映“当前材质取值命中哪个预设”，不能无条件回到 None：
    // applyPreset() 末尾的 commitMaterialEdit() 会回调本函数，若在此重置索引，
    // 刚选中的预设文字会立刻被改回 None（用户看到的就是“选了没反应”）。
    const QString presetName = presetNameFor(mat);
    const int presetIdx = presetName.isEmpty() ? 0 : m_presetCombo->findData(presetName);
    m_presetCombo->setCurrentIndex(presetIdx >= 0 ? presetIdx : 0);

    if (mat)
    {
        setButtonColor(m_ambientColorBtn, mat->getAmbient(osg::Material::FRONT));
        setButtonColor(m_diffuseColorBtn, mat->getDiffuse(osg::Material::FRONT));
        setButtonColor(m_specularColorBtn, mat->getSpecular(osg::Material::FRONT));
        setButtonColor(m_emissionColorBtn, mat->getEmission(osg::Material::FRONT));
        m_shininessSpin->setValue(mat->getShininess(osg::Material::FRONT));

        float alpha = mat->getDiffuse(osg::Material::FRONT).a();
        m_alphaSlider->setValue(static_cast<int>(alpha * 100));
        m_alphaSpin->setValue(alpha);

        // Color mode
        osg::Material::ColorMode colorMode = mat->getColorMode();
        for (int i = 0; i < m_colorModeCombo->count(); ++i)
        {
            if (m_colorModeCombo->itemData(i).toInt() == static_cast<int>(colorMode))
            {
                m_colorModeCombo->setCurrentIndex(i);
                break;
            }
        }
    }
    else
    {
        setButtonColor(m_ambientColorBtn, osg::Vec4(0.2f, 0.2f, 0.2f, 1.0f));
        setButtonColor(m_diffuseColorBtn, osg::Vec4(0.8f, 0.8f, 0.8f, 1.0f));
        setButtonColor(m_specularColorBtn, osg::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
        setButtonColor(m_emissionColorBtn, osg::Vec4(0.0f, 0.0f, 0.0f, 1.0f));
        m_shininessSpin->setValue(0);
        m_alphaSlider->setValue(100);
        m_alphaSpin->setValue(1.0);
        m_colorModeCombo->setCurrentIndex(0); // AMBIENT_AND_DIFFUSE
    }

    // Blend mode
    osg::StateAttribute* blend = ss->getAttribute(osg::StateAttribute::BLENDFUNC);
    if (!blend)
    {
        m_blendModeCombo->setCurrentIndex(0); // Off
    }
    else
    {
        osg::BlendFunc* bf = dynamic_cast<osg::BlendFunc*>(blend);
        if (bf && bf->getDestination() == osg::BlendFunc::ONE)
            m_blendModeCombo->setCurrentIndex(2); // Additive
        else
            m_blendModeCombo->setCurrentIndex(1); // Standard Alpha
    }

    // Depth write
    m_depthWriteCheck->setChecked(true);
    osg::StateAttribute* depth = ss->getAttribute(osg::StateAttribute::DEPTH);
    if (depth)
    {
        osg::Depth* d = dynamic_cast<osg::Depth*>(depth);
        if (d) m_depthWriteCheck->setChecked(d->getWriteMask());
    }

    // Cull face
    m_cullFaceCombo->setCurrentIndex(0); // Back (default)
    osg::StateAttribute* cull = ss->getAttribute(osg::StateAttribute::CULLFACE);
    if (!cull)
    {
        // Cull face is OFF = two-sided
        m_cullFaceCombo->setCurrentIndex(1); // Off (Two-Sided)
    }
    else
    {
        osg::CullFace* cf = dynamic_cast<osg::CullFace*>(cull);
        if (cf)
        {
            osg::CullFace::Mode mode = cf->getMode();
            for (int i = 0; i < m_cullFaceCombo->count(); ++i)
            {
                if (m_cullFaceCombo->itemData(i).toInt() == static_cast<int>(mode))
                {
                    m_cullFaceCombo->setCurrentIndex(i);
                    break;
                }
            }
        }
    }

    // Shade model
    m_shadeModelCombo->setCurrentIndex(0); // Smooth (default)
    osg::StateAttribute* shadeModel = ss->getAttribute(osg::StateAttribute::SHADEMODEL);
    if (shadeModel)
    {
        osg::ShadeModel* sm = dynamic_cast<osg::ShadeModel*>(shadeModel);
        if (sm)
        {
            if (sm->getMode() == GL_FLAT)
                m_shadeModelCombo->setCurrentIndex(1);
        }
    }

    // Polygon mode：不读节点 StateSet，绘制模式的实际归属在视图上
    syncPolygonModeCombo();

    // Line width
    m_lineWidthSpin->setValue(1.0);
    osg::StateAttribute* lineWidth = ss->getAttribute(osg::StateAttribute::LINEWIDTH);
    if (lineWidth)
    {
        osg::LineWidth* lw = dynamic_cast<osg::LineWidth*>(lineWidth);
        if (lw) m_lineWidthSpin->setValue(lw->getWidth());
    }

    // Point size
    m_pointSizeSpin->setValue(1.0);
    osg::StateAttribute* pointSize = ss->getAttribute(osg::StateAttribute::POINT);
    if (pointSize)
    {
        osg::Point* ps = dynamic_cast<osg::Point*>(pointSize);
        if (ps) m_pointSizeSpin->setValue(ps->getSize());
    }

    // Polygon offset
    m_polyOffsetFactor->setValue(0.0);
    m_polyOffsetUnits->setValue(0.0);
    osg::StateAttribute* polyOffset = ss->getAttribute(osg::StateAttribute::POLYGONOFFSET);
    if (polyOffset)
    {
        osg::PolygonOffset* po = dynamic_cast<osg::PolygonOffset*>(polyOffset);
        if (po)
        {
            m_polyOffsetFactor->setValue(po->getFactor());
            m_polyOffsetUnits->setValue(po->getUnits());
        }
    }

    m_updatingMaterial = false;

    syncMaterialPreview();
}

void MaterialPage::syncMaterialPreview()
{
    if (!m_materialPreview || !m_diffuseColorBtn)
        return;

    auto colorOf = [](QPushButton* btn, const QColor& fallback) -> QColor {
        const QVariant v = btn->property("osg_color");
        return v.isValid() ? v.value<QColor>() : fallback;
    };

    m_materialPreview->setDiffuseColor(colorOf(m_diffuseColorBtn, QColor(204, 204, 204)));
    m_materialPreview->setSpecularColor(colorOf(m_specularColorBtn, QColor(0, 0, 0)));
    m_materialPreview->setEmissiveColor(colorOf(m_emissionColorBtn, QColor(0, 0, 0)), 1.0f);
    m_materialPreview->setShininess(static_cast<float>(m_shininessSpin->value()));
    m_materialPreview->setOpacity(static_cast<float>(m_alphaSpin->value()));
    m_materialPreview->setTwoSided(m_cullFaceCombo->currentData().toInt() == -1);
}

void MaterialPage::onMaterialColorClicked(int component)
{
    osg::Node* node = m_ctx->effectiveNode();
    if (!node) return;

    // 只读获取当前颜色作为对话框初始值（不创建 StateSet）
    osg::StateSet* ss = node->getStateSet();
    osg::Material* mat = ss ? dynamic_cast<osg::Material*>(ss->getAttribute(osg::StateAttribute::MATERIAL)) : nullptr;
    if (!mat && !m_materialEnabled->isChecked()) return;

    osg::Vec4 currentColor;
    switch (component)
    {
    case 0: currentColor = mat ? mat->getAmbient(osg::Material::FRONT)  : osg::Vec4(0.2f, 0.2f, 0.2f, 1.0f); break;
    case 1: currentColor = mat ? mat->getDiffuse(osg::Material::FRONT)  : osg::Vec4(0.8f, 0.8f, 0.8f, 1.0f); break;
    case 2: currentColor = mat ? mat->getSpecular(osg::Material::FRONT) : osg::Vec4(0.0f, 0.0f, 0.0f, 1.0f); break;
    case 3: currentColor = mat ? mat->getEmission(osg::Material::FRONT) : osg::Vec4(0.0f, 0.0f, 0.0f, 1.0f); break;
    default: return;
    }

    QColor initial = QColor::fromRgbF(
        qBound(0.0, static_cast<double>(currentColor.r()), 1.0),
        qBound(0.0, static_cast<double>(currentColor.g()), 1.0),
        qBound(0.0, static_cast<double>(currentColor.b()), 1.0),
        qBound(0.0, static_cast<double>(currentColor.a()), 1.0));

    QColor selected = QColorDialog::getColor(initial, this, QCoreApplication::translate("NodeEditorDock", "Select Color"), QColorDialog::ShowAlphaChannel);
    if (!selected.isValid()) return;

    const osg::Vec4 newColor(selected.redF(), selected.greenF(), selected.blueF(), selected.alphaF());

    // 同步按钮颜色（applyMaterialChanges 从按钮读取颜色）
    QPushButton* btn = nullptr;
    switch (component)
    {
    case 0: btn = m_ambientColorBtn; break;
    case 1: btn = m_diffuseColorBtn; break;
    case 2: btn = m_specularColorBtn; break;
    case 3: btn = m_emissionColorBtn; break;
    }
    if (btn) setButtonColor(btn, newColor);

    // 复用实时预览状态机：快照 → 就地修改（按作用域） → 立即提交
    if (m_materialUndoEntries.empty())
        captureMaterialUndoSnapshot();

    const std::map<osg::StateSet*, int> shareCount = countSceneStateSetShares(
        m_ctx->view ? m_ctx->view->getSceneData() : nullptr);

    for (osg::Node* n : materialTargets())
    {
        osg::StateSet* s = detachMaterialStateSet(n, shareCount);
        osg::Material* m = dynamic_cast<osg::Material*>(s->getAttribute(osg::StateAttribute::MATERIAL));
        if (!m)
        {
            m = new osg::Material;
            s->setAttribute(m);
        }
        switch (component)
        {
        case 0: m->setAmbient(osg::Material::FRONT_AND_BACK, newColor); break;
        case 1: m->setDiffuse(osg::Material::FRONT_AND_BACK, newColor); break;
        case 2: m->setSpecular(osg::Material::FRONT_AND_BACK, newColor); break;
        case 3: m->setEmission(osg::Material::FRONT_AND_BACK, newColor); break;
        }
        s->setAssociatedModes(m, osg::StateAttribute::ON);
    }

    m_materialPreviewDirty = true;
    commitMaterialEdit();  // 颜色选择是离散操作，立即提交
}

namespace {
const QHash<QString, MaterialPreset>& materialPresets()
{
    // Classic material presets: Ambient, Diffuse, Specular, Emission, Shininess, Alpha, BlendMode(0=Off,1=Alpha,2=Additive)
    static const QHash<QString, MaterialPreset> presets = {
        {"Gold",       {{0.33,0.22,0.03,1}, {0.78,0.57,0.04,1}, {0.99,0.91,0.61,1}, {0,0,0,1}, 27.8f, 1.0f, 0}},
        {"Silver",     {{0.27,0.27,0.27,1}, {0.78,0.78,0.78,1}, {0.97,0.97,0.97,1}, {0,0,0,1}, 51.2f, 1.0f, 0}},
        {"Copper",     {{0.33,0.18,0.08,1}, {0.78,0.46,0.18,1}, {0.99,0.81,0.61,1}, {0,0,0,1}, 27.8f, 1.0f, 0}},
        {"Bronze",     {{0.33,0.22,0.07,1}, {0.71,0.46,0.16,1}, {0.39,0.27,0.17,1}, {0,0,0,1}, 12.8f, 1.0f, 0}},
        {"Chrome",     {{0.37,0.37,0.37,1}, {0.78,0.78,0.78,1}, {0.97,0.97,0.97,1}, {0,0,0,1}, 76.8f, 1.0f, 0}},
        {"Ruby",       {{0.35,0.05,0.05,1}, {0.75,0.12,0.12,1}, {0.95,0.55,0.55,1}, {0,0,0,1}, 38.4f, 0.85f, 1}},
        {"Emerald",    {{0.05,0.35,0.07,1}, {0.12,0.75,0.15,1}, {0.55,0.95,0.55,1}, {0,0,0,1}, 38.4f, 0.85f, 1}},
        {"Jade",       {{0.06,0.22,0.09,1}, {0.14,0.55,0.19,1}, {0.33,0.72,0.38,1}, {0.04,0.06,0.04,1}, 12.8f, 0.92f, 1}},
        {"Glass",      {{0.05,0.05,0.08,1}, {0.15,0.18,0.25,1}, {0.75,0.78,0.85,1}, {0.03,0.03,0.05,1}, 76.8f, 0.35f, 1}},
        {"PlasticRed", {{0.20,0.02,0.02,1}, {0.80,0.05,0.05,1}, {0.60,0.40,0.40,1}, {0,0,0,1}, 32.0f, 1.0f, 0}},
        {"PlasticGreen",{{0.02,0.20,0.02,1}, {0.05,0.80,0.05,1}, {0.40,0.60,0.40,1}, {0,0,0,1}, 32.0f, 1.0f, 0}},
        {"PlasticBlue", {{0.02,0.02,0.20,1}, {0.05,0.05,0.80,1}, {0.40,0.40,0.60,1}, {0,0,0,1}, 32.0f, 1.0f, 0}},
        {"PlasticWhite",{{0.40,0.40,0.40,1}, {0.85,0.85,0.85,1}, {0.90,0.90,0.90,1}, {0,0,0,1}, 32.0f, 1.0f, 0}},
        {"RubberBlack",{{0.02,0.02,0.02,1}, {0.14,0.14,0.14,1}, {0.10,0.10,0.10,1}, {0,0,0,1}, 6.0f, 1.0f, 0}},
        {"RubberRed",  {{0.05,0.01,0.01,1}, {0.50,0.04,0.04,1}, {0.20,0.06,0.06,1}, {0,0,0,1}, 6.0f, 1.0f, 0}},
        {"Ceramic",    {{0.20,0.20,0.22,1}, {0.88,0.88,0.90,1}, {0.95,0.95,0.95,1}, {0.05,0.05,0.05,1}, 64.0f, 1.0f, 0}},
    };
    return presets;
}

namespace {
bool vec4Near(const osg::Vec4& a, const osg::Vec4& b)
{
    // 颜色经 QColor 8bit 量化后写回材质，比较时需留出量化误差
    return std::abs(a.r() - b.r()) < 0.01f && std::abs(a.g() - b.g()) < 0.01f
        && std::abs(a.b() - b.b()) < 0.01f && std::abs(a.a() - b.a()) < 0.01f;
}
} // namespace

QString presetNameFor(const osg::Material* mat)
{
    if (!mat) return QString();

    const osg::Vec4 diffuse = mat->getDiffuse(osg::Material::FRONT);
    for (auto it = materialPresets().cbegin(); it != materialPresets().cend(); ++it)
    {
        const MaterialPreset& p = it.value();
        if (!vec4Near(mat->getAmbient(osg::Material::FRONT), p.ambient)) continue;
        if (!vec4Near(diffuse, p.diffuse)) continue;
        if (!vec4Near(mat->getSpecular(osg::Material::FRONT), p.specular)) continue;
        if (!vec4Near(mat->getEmission(osg::Material::FRONT), p.emission)) continue;
        if (std::abs(mat->getShininess(osg::Material::FRONT) - p.shininess) > 0.05f) continue;
        if (std::abs(diffuse.a() - p.alpha) > 0.01f) continue;
        return it.key();
    }
    return QString();
}

// 统计整棵场景中每个 StateSet 被多少个节点引用：
// 编辑目标与其他节点共享同一 StateSet 时需写时复制，避免“改一个牵连一片”
std::map<osg::StateSet*, int> countSceneStateSetShares(osg::Node* sceneRoot)
{
    std::map<osg::StateSet*, int> counts;
    if (!sceneRoot) return counts;

    class Counter : public osg::NodeVisitor
    {
    public:
        Counter() : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN) {}
        void apply(osg::Node& n) override
        {
            if (n.getStateSet()) ++(*counts)[n.getStateSet()];
            traverse(n);
        }
        std::map<osg::StateSet*, int>* counts = nullptr;
    };

    Counter counter;
    counter.counts = &counts;
    sceneRoot->accept(counter);
    return counts;
}

// 比较编辑器写入的材质相关属性子集是否一致（其他属性不参与判断）
bool stateSetsMaterialEqual(osg::StateSet* a, osg::StateSet* b)
{
    if (a == b) return true;
    if (!a || !b) return false;

    // Material（四色 + 颜色模式 + 高光）
    auto* ma = dynamic_cast<osg::Material*>(a->getAttribute(osg::StateAttribute::MATERIAL));
    auto* mb = dynamic_cast<osg::Material*>(b->getAttribute(osg::StateAttribute::MATERIAL));
    if (!!ma != !!mb) return false;
    if (ma && mb)
    {
        if (ma->getColorMode() != mb->getColorMode()) return false;
        if (ma->getAmbient(osg::Material::FRONT)  != mb->getAmbient(osg::Material::FRONT))  return false;
        if (ma->getDiffuse(osg::Material::FRONT)  != mb->getDiffuse(osg::Material::FRONT))  return false;
        if (ma->getSpecular(osg::Material::FRONT) != mb->getSpecular(osg::Material::FRONT)) return false;
        if (ma->getEmission(osg::Material::FRONT) != mb->getEmission(osg::Material::FRONT)) return false;
        if (ma->getShininess(osg::Material::FRONT) != mb->getShininess(osg::Material::FRONT)) return false;
    }

    // BlendFunc
    auto* bfa = dynamic_cast<osg::BlendFunc*>(a->getAttribute(osg::StateAttribute::BLENDFUNC));
    auto* bfb = dynamic_cast<osg::BlendFunc*>(b->getAttribute(osg::StateAttribute::BLENDFUNC));
    if (!!bfa != !!bfb) return false;
    if (bfa && bfb && (bfa->getSource() != bfb->getSource() ||
                       bfa->getDestination() != bfb->getDestination())) return false;

    // Depth
    auto* da = dynamic_cast<osg::Depth*>(a->getAttribute(osg::StateAttribute::DEPTH));
    auto* db = dynamic_cast<osg::Depth*>(b->getAttribute(osg::StateAttribute::DEPTH));
    if (!!da != !!db) return false;
    if (da && db && da->getWriteMask() != db->getWriteMask()) return false;

    // CullFace
    auto* cfa = dynamic_cast<osg::CullFace*>(a->getAttribute(osg::StateAttribute::CULLFACE));
    auto* cfb = dynamic_cast<osg::CullFace*>(b->getAttribute(osg::StateAttribute::CULLFACE));
    if (!!cfa != !!cfb) return false;
    if (cfa && cfb && cfa->getMode() != cfb->getMode()) return false;

    // ShadeModel：applyMaterialChanges 无条件写入（默认值也写），快照中可能
    // 没有；无属性视同默认 SMOOTH，按语义等价比较，否则"改回原值"永远判为
    // 有变化。PolygonMode 已不再由本页写入，但仍参与比较：模型自带或旧快照
    // 里可能残留节点级绘制模式，撤销恢复后不能误判为"没变化"。
    auto* sma = dynamic_cast<osg::ShadeModel*>(a->getAttribute(osg::StateAttribute::SHADEMODEL));
    auto* smb = dynamic_cast<osg::ShadeModel*>(b->getAttribute(osg::StateAttribute::SHADEMODEL));
    const osg::ShadeModel::Mode shadeA = sma ? sma->getMode() : osg::ShadeModel::SMOOTH;
    const osg::ShadeModel::Mode shadeB = smb ? smb->getMode() : osg::ShadeModel::SMOOTH;
    if (shadeA != shadeB) return false;

    auto* pma = dynamic_cast<osg::PolygonMode*>(a->getAttribute(osg::StateAttribute::POLYGONMODE));
    auto* pmb = dynamic_cast<osg::PolygonMode*>(b->getAttribute(osg::StateAttribute::POLYGONMODE));
    const osg::PolygonMode::Mode pmodeA = pma ? pma->getMode(osg::PolygonMode::FRONT_AND_BACK)
                                              : osg::PolygonMode::FILL;
    const osg::PolygonMode::Mode pmodeB = pmb ? pmb->getMode(osg::PolygonMode::FRONT_AND_BACK)
                                              : osg::PolygonMode::FILL;
    if (pmodeA != pmodeB) return false;

    // LineWidth / Point / PolygonOffset
    auto* lwa = dynamic_cast<osg::LineWidth*>(a->getAttribute(osg::StateAttribute::LINEWIDTH));
    auto* lwb = dynamic_cast<osg::LineWidth*>(b->getAttribute(osg::StateAttribute::LINEWIDTH));
    if (!!lwa != !!lwb) return false;
    if (lwa && lwb && lwa->getWidth() != lwb->getWidth()) return false;

    auto* pta = dynamic_cast<osg::Point*>(a->getAttribute(osg::StateAttribute::POINT));
    auto* ptb = dynamic_cast<osg::Point*>(b->getAttribute(osg::StateAttribute::POINT));
    if (!!pta != !!ptb) return false;
    if (pta && ptb && pta->getSize() != ptb->getSize()) return false;

    auto* poa = dynamic_cast<osg::PolygonOffset*>(a->getAttribute(osg::StateAttribute::POLYGONOFFSET));
    auto* pob = dynamic_cast<osg::PolygonOffset*>(b->getAttribute(osg::StateAttribute::POLYGONOFFSET));
    if (!!poa != !!pob) return false;
    if (poa && pob && (poa->getFactor() != pob->getFactor() ||
                       poa->getUnits()  != pob->getUnits())) return false;

    // 模式位（编辑器写入的集合）。renderingHint 不参与比较：
    // applyMaterialChanges 在 blend Off 时无条件把它规范化为 OPAQUE_BIN，
    // 而快照可能仍是 DEFAULT_BIN，比较它会让"改回原值"的 no-op 抑制
    // 失效；该值由 BLENDFUNC 存在性推导（两者成对写入），无需单独比较。
    // 未显式设置的模式位是 INHERIT，applyMaterialChanges 把关断状态规范化
    // 为显式 OFF；两者对编辑器语义等价（编辑器 UI 不读取继承链），否则
    // 快照（INHERIT）与写回原值后的状态（OFF）永远不相等。
    const auto normMode = [](osg::StateAttribute::GLModeValue v) {
        return v == osg::StateAttribute::INHERIT ? osg::StateAttribute::OFF : v;
    };
    if (normMode(a->getMode(GL_CULL_FACE)) != normMode(b->getMode(GL_CULL_FACE))) return false;
    if (normMode(a->getMode(GL_POLYGON_OFFSET_FILL)) != normMode(b->getMode(GL_POLYGON_OFFSET_FILL))) return false;

    return true;
}

// 绘制模式镜像：下拉框的 itemData 就是 osg::PolygonMode::Mode
OSGWidget::DisplayMode displayModeForPolygonMode(int polygonMode)
{
    switch (static_cast<osg::PolygonMode::Mode>(polygonMode))
    {
    case osg::PolygonMode::LINE:  return OSGWidget::Wireframe;
    case osg::PolygonMode::POINT: return OSGWidget::Points;
    default:                      return OSGWidget::Solid;
    }
}

int polygonModeForDisplayMode(OSGWidget::DisplayMode mode)
{
    switch (mode)
    {
    // 组合框没有“实体+线框”项：该模式的实体 pass 仍为填充，按线框展示最接近
    case OSGWidget::Wireframe:
    case OSGWidget::SolidAndWireframe: return static_cast<int>(osg::PolygonMode::LINE);
    case OSGWidget::Points:            return static_cast<int>(osg::PolygonMode::POINT);
    default:                           return static_cast<int>(osg::PolygonMode::FILL);
    }
}
} // namespace

void MaterialPage::syncPolygonModeCombo()
{
    if (!m_polygonModeCombo) return;

    // 程序化刷新不能触发提交；同时保留调用方原有的批量刷新状态
    // （updateMaterialUI 会带着 m_updatingMaterial = true 调用本函数）。
    const bool wasUpdating = m_updatingMaterial;
    m_updatingMaterial = true;

    const int target = polygonModeForDisplayMode(
        m_ctx->view ? m_ctx->view->displayMode() : OSGWidget::Solid);
    for (int i = 0; i < m_polygonModeCombo->count(); ++i)
    {
        if (m_polygonModeCombo->itemData(i).toInt() == target)
        {
            m_polygonModeCombo->setCurrentIndex(i);
            break;
        }
    }

    m_updatingMaterial = wasUpdating;
}

void MaterialPage::applyMaterialChanges(osg::Node* /*node*/, osg::StateSet* ss)
{
    if (!ss) return;

    if (!m_materialEnabled->isChecked())
    {
        ss->removeAttribute(osg::StateAttribute::MATERIAL);
    }
    else
    {
        osg::Material* mat = dynamic_cast<osg::Material*>(ss->getAttribute(osg::StateAttribute::MATERIAL));
        if (!mat)
        {
            mat = new osg::Material;
            ss->setAttribute(mat);
        }

        // Color mode
        osg::Material::ColorMode colorMode = static_cast<osg::Material::ColorMode>(m_colorModeCombo->currentData().toInt());
        mat->setColorMode(colorMode);

        // Read current colors from UI buttons (they store osg_color property)
        auto colorFromBtn = [](QPushButton* btn) -> osg::Vec4 {
            QVariant v = btn->property("osg_color");
            if (!v.isValid()) return osg::Vec4(0, 0, 0, 1);
            QColor c = v.value<QColor>();
            return osg::Vec4(c.redF(), c.greenF(), c.blueF(), c.alphaF());
        };

        osg::Vec4 ambient  = colorFromBtn(m_ambientColorBtn);
        osg::Vec4 diffuse  = colorFromBtn(m_diffuseColorBtn);
        osg::Vec4 specular = colorFromBtn(m_specularColorBtn);
        osg::Vec4 emission = colorFromBtn(m_emissionColorBtn);

        float alpha = static_cast<float>(m_alphaSpin->value());
        diffuse.a() = alpha;

        mat->setAmbient(osg::Material::FRONT_AND_BACK, ambient);
        mat->setDiffuse(osg::Material::FRONT_AND_BACK, diffuse);
        mat->setSpecular(osg::Material::FRONT_AND_BACK, specular);
        mat->setEmission(osg::Material::FRONT_AND_BACK, emission);
        mat->setShininess(osg::Material::FRONT_AND_BACK, static_cast<float>(m_shininessSpin->value()));

        ss->setAssociatedModes(mat, osg::StateAttribute::ON);
    }

    // Blend mode
    int blendMode = m_blendModeCombo->currentData().toInt();
    if (blendMode == 0)
    {
        ss->removeAttribute(osg::StateAttribute::BLENDFUNC);
        ss->setRenderingHint(osg::StateSet::OPAQUE_BIN);
    }
    else if (blendMode == 1)
    {
        osg::BlendFunc* bf = new osg::BlendFunc(osg::BlendFunc::SRC_ALPHA, osg::BlendFunc::ONE_MINUS_SRC_ALPHA);
        ss->setAttributeAndModes(bf, osg::StateAttribute::ON);
        ss->setRenderingHint(osg::StateSet::TRANSPARENT_BIN);
    }
    else if (blendMode == 2)
    {
        osg::BlendFunc* bf = new osg::BlendFunc(osg::BlendFunc::SRC_ALPHA, osg::BlendFunc::ONE);
        ss->setAttributeAndModes(bf, osg::StateAttribute::ON);
        ss->setRenderingHint(osg::StateSet::TRANSPARENT_BIN);
    }

    // Depth write
    if (m_depthWriteCheck->isChecked())
    {
        ss->removeAttribute(osg::StateAttribute::DEPTH);
    }
    else
    {
        osg::Depth* depth = new osg::Depth;
        depth->setWriteMask(false);
        ss->setAttributeAndModes(depth, osg::StateAttribute::ON);
    }

    // Cull face
    int cullMode = m_cullFaceCombo->currentData().toInt();
    if (cullMode == -1)
    {
        // Off (two-sided)
        ss->setMode(GL_CULL_FACE, osg::StateAttribute::OFF);
        ss->removeAttribute(osg::StateAttribute::CULLFACE);
    }
    else
    {
        osg::CullFace* cf = new osg::CullFace(static_cast<osg::CullFace::Mode>(cullMode));
        ss->setAttributeAndModes(cf, osg::StateAttribute::ON);
    }

    // Shade model
    osg::ShadeModel::Mode shadeMode = static_cast<osg::ShadeModel::Mode>(m_shadeModelCombo->currentData().toInt());
    osg::ShadeModel* sm = new osg::ShadeModel(shadeMode);
    ss->setAttribute(sm);

    // Polygon mode：绘制模式由 OSGWidget 以 OVERRIDE 设在场景内容根上，
    // 这里绝不写节点级 PolygonMode——否则它会盖住继承的绘制模式，工具栏的
    // 实体/线框切换就对这棵子树失效。下拉框只驱动/镜像视图（见构造函数）。

    // Line width
    if (m_lineWidthSpin->value() > 1.0)
    {
        osg::LineWidth* lw = new osg::LineWidth(static_cast<float>(m_lineWidthSpin->value()));
        ss->setAttribute(lw);
    }
    else
    {
        ss->removeAttribute(osg::StateAttribute::LINEWIDTH);
    }

    // Point size
    if (m_pointSizeSpin->value() > 1.0)
    {
        osg::Point* ps = new osg::Point(static_cast<float>(m_pointSizeSpin->value()));
        ss->setAttribute(ps);
    }
    else
    {
        ss->removeAttribute(osg::StateAttribute::POINT);
    }

    // Polygon offset
    float offsetF = static_cast<float>(m_polyOffsetFactor->value());
    float offsetU = static_cast<float>(m_polyOffsetUnits->value());
    if (offsetF != 0.0f || offsetU != 0.0f)
    {
        osg::PolygonOffset* po = new osg::PolygonOffset(offsetF, offsetU);
        ss->setAttributeAndModes(po, osg::StateAttribute::ON);
    }
    else
    {
        ss->removeAttribute(osg::StateAttribute::POLYGONOFFSET);
        ss->setMode(GL_POLYGON_OFFSET_FILL, osg::StateAttribute::OFF);
    }
}

std::vector<osg::Node*> MaterialPage::materialTargets() const
{
    std::vector<osg::Node*> targets;
    osg::Node* node = m_ctx->effectiveNode();
    if (!node) return targets;

    if (!m_materialScopeCombo || m_materialScopeCombo->currentData().toInt() == 0)
    {
        targets.push_back(node);
        return targets;
    }

    // 整个子树：收集有自身 StateSet 的节点和 Geode（叶子渲染节点）。
    // 只改顶层 Group 时，子节点自带的 StateSet 会覆盖继承，看不到效果。
    class TargetCollector : public osg::NodeVisitor
    {
    public:
        TargetCollector() : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN) {}
        void apply(osg::Node& n) override
        {
            if (n.getStateSet() || dynamic_cast<osg::Geode*>(&n))
                targets.push_back(&n);
            traverse(n);
        }
        std::vector<osg::Node*> targets;
    };

    TargetCollector collector;
    node->accept(collector);
    return collector.targets;
}

osg::StateSet* MaterialPage::detachMaterialStateSet(osg::Node* node,
                                                      const std::map<osg::StateSet*, int>& shareCount)
{
    osg::StateSet* ss = node->getStateSet();
    if (!ss) return node->getOrCreateStateSet();

    auto it = shareCount.find(ss);
    if (it == shareCount.end() || it->second <= 1) return ss;

    // 共享 StateSet：先深拷贝一份再修改（写时复制）。
    // 不设置 DEEP_COPY_TEXTURES/IMAGES：贴图对象保持共享，仅拷贝材质等属性。
    osg::ref_ptr<osg::StateSet> clone = dynamic_cast<osg::StateSet*>(
        ss->clone(osg::CopyOp::DEEP_COPY_STATESETS | osg::CopyOp::DEEP_COPY_STATEATTRIBUTES));
    node->setStateSet(clone.get());
    return clone.get();
}

void MaterialPage::captureMaterialUndoSnapshot()
{
    m_materialUndoEntries.clear();

    const std::map<osg::StateSet*, int> shareCount = countSceneStateSetShares(
        m_ctx->view ? m_ctx->view->getSceneData() : nullptr);

    for (osg::Node* n : materialTargets())
    {
        MaterialUndoEntry entry;
        entry.node = n;
        osg::StateSet* oldSS = n->getStateSet();
        if (oldSS)
        {
            auto it = shareCount.find(oldSS);
            const bool shared = it != shareCount.end() && it->second > 1;
            if (shared)
            {
                // 共享对象不会被就地修改（走写时复制），直接持有原引用，
                // 撤销/恢复时还原为同一对象，保持节点间的共享关系
                entry.oldSS = oldSS;
            }
            else
            {
                // 私有 StateSet 会被就地修改，必须预先深拷贝
                entry.oldSS = dynamic_cast<osg::StateSet*>(
                    oldSS->clone(osg::CopyOp::DEEP_COPY_STATESETS |
                                 osg::CopyOp::DEEP_COPY_STATEATTRIBUTES));
            }
        }
        m_materialUndoEntries.push_back(std::move(entry));
    }
}

void MaterialPage::onMaterialControlChanged()
{
    if (m_updatingMaterial || !m_ctx->hasTarget()) return;
    if (!m_ctx->effectiveNode()) return;

    // 首次修改：捕获预览前快照；后续连续修改沿用同一快照
    if (m_materialUndoEntries.empty())
        captureMaterialUndoSnapshot();

    const std::map<osg::StateSet*, int> shareCount = countSceneStateSetShares(
        m_ctx->view ? m_ctx->view->getSceneData() : nullptr);

    for (osg::Node* n : materialTargets())
    {
        osg::StateSet* ss = detachMaterialStateSet(n, shareCount);
        applyMaterialChanges(n, ss);
    }

    m_materialPreviewDirty = true;
    if (m_materialPreviewTimer) m_materialPreviewTimer->start();
    syncMaterialPreview();
    if (m_ctx->view) m_ctx->view->update();
}

void MaterialPage::commitMaterialEdit()
{
    if (!m_materialPreviewDirty || m_materialUndoEntries.empty()) return;

    // 先把待提交状态取走再 push：push 会同步触发 indexChanged -> 场景树重建
    // -> 恢复选中触发 currentChanged -> setNode() -> flushPendingEdits()
    // 重入本函数。若此时快照仍在、dirty 仍为 true，重入又会 push 一条命令，
    // 形成无限递归（实测栈溢出）。
    std::vector<MaterialUndoEntry> entries = std::move(m_materialUndoEntries);
    m_materialUndoEntries.clear();
    m_materialPreviewDirty = false;

    // 任一目标发生变化才产生撤销条目；全部等价则就地恢复（no-op 抑制）
    bool anyChange = false;
    for (auto& e : entries)
    {
        osg::Node* n = e.node.get();
        if (!n) continue;
        if (!stateSetsMaterialEqual(e.oldSS.get(), n->getStateSet()))
        {
            anyChange = true;
            break;
        }
    }

    if (!anyChange)
    {
        for (auto& e : entries)
        {
            osg::Node* n = e.node.get();
            if (n) n->setStateSet(e.oldSS.get());
        }
    }
    else
    {
        m_ctx->undo->beginMacro(QCoreApplication::translate("NodeEditorDock", "Change Material"));
        for (auto& e : entries)
        {
            osg::Node* n = e.node.get();
            if (!n) continue;
            if (stateSetsMaterialEqual(e.oldSS.get(), n->getStateSet())) continue;
            auto* cmd = new StateSetCommand(n, nullptr, QCoreApplication::translate("NodeEditorDock", "Change Material"));
            cmd->adoptOldStateSet(e.oldSS.get());
            cmd->setNewStateSet(n->getStateSet());
            m_ctx->undo->push(cmd);
        }
        m_ctx->undo->endMacro();
    }

    updateMaterialUI();
}

void MaterialPage::applyPreset(const QString& presetName)
{
    // 预设值集中定义在 materialPresets()：预设下拉框也靠它反推当前材质命中的预设
    const auto& presets = materialPresets();
    auto it = presets.find(presetName);
    if (it == presets.end()) return;

    const MaterialPreset& p = it.value();

    // 设置控件值（抑制信号），随后统一走实时预览 + 立即提交
    m_updatingMaterial = true;

    // Enable material first
    m_materialEnabled->setChecked(true);

    // Set color mode to AMBIENT_AND_DIFFUSE (use material colors)
    m_colorModeCombo->setCurrentIndex(0);

    // Set colors on buttons
    setButtonColor(m_ambientColorBtn, p.ambient);
    setButtonColor(m_diffuseColorBtn, p.diffuse);
    setButtonColor(m_specularColorBtn, p.specular);
    setButtonColor(m_emissionColorBtn, p.emission);

    // Shininess
    m_shininessSpin->setValue(p.shininess);

    // Alpha
    m_alphaSlider->setValue(static_cast<int>(p.alpha * 100));
    m_alphaSpin->setValue(p.alpha);

    // Blend mode
    int blendIdx = m_blendModeCombo->findData(p.blendMode);
    if (blendIdx >= 0) m_blendModeCombo->setCurrentIndex(blendIdx);

    // Depth write: enable for opaque, disable for transparent
    m_depthWriteCheck->setChecked(p.blendMode == 0);

    m_updatingMaterial = false;

    // 快照 + 就地应用 + 立即提交（预设是离散操作）
    onMaterialControlChanged();
    commitMaterialEdit();
}

void MaterialPage::sync()
{
    updateMaterialUI();
}

void MaterialPage::flushPending()
{
    commitMaterialEdit();
}

void MaterialPage::setButtonColor(QPushButton* btn, const osg::Vec4& color)
{
    int r = static_cast<int>(color.r() * 255);
    int g = static_cast<int>(color.g() * 255);
    int b = static_cast<int>(color.b() * 255);
    int a = static_cast<int>(color.a() * 255);
    QColor c(r, g, b, a);
    // Use stylesheet for color indicator buttons - QPalette is overridden by theme QSS.
    // Widget-level stylesheet takes priority over application-level QSS.
    QString textColor = (r + g + b) / 3 < 128 ? "white" : "black";
    btn->setStyleSheet(
        QString("QPushButton { background-color: %1; color: %2; "
                "border: 1px solid #666; border-radius: 3px; padding: 2px 6px; }"
                "QPushButton:hover { border: 2px solid #aaa; }")
            .arg(c.name(QColor::HexArgb), textColor));
    btn->setText(QString("%1, %2, %3, %4").arg(r).arg(g).arg(b).arg(a));
    btn->setProperty("osg_color", c);
}

