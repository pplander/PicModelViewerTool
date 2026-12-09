#include "ui/NodeEditorDock.h"
#include "render/OSGWidget.h"
#include "commands/EditCommand.h"
#include "ui/MaterialPreviewWidget.h"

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

// NodeEditorDock 的 Material 标签页。


// ============================================================================
// Material Tab
// ============================================================================

QWidget* NodeEditorDock::createMaterialTab()
{
    QWidget* page = new QWidget;
    QVBoxLayout* layout = new QVBoxLayout(page);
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
    QGroupBox* presetGroup = new QGroupBox(tr("Material Presets"));
    QFormLayout* presetForm = new QFormLayout(presetGroup);
    presetForm->setContentsMargins(4, 4, 4, 4);

    m_presetCombo = new QComboBox;
    m_presetCombo->setObjectName(QStringLiteral("comboMaterialPreset"));
    m_presetCombo->addItem(tr("None"), QString());
    m_presetCombo->addItem(tr("Gold"), "Gold");
    m_presetCombo->addItem(tr("Silver"), "Silver");
    m_presetCombo->addItem(tr("Copper"), "Copper");
    m_presetCombo->addItem(tr("Bronze"), "Bronze");
    m_presetCombo->addItem(tr("Chrome"), "Chrome");
    m_presetCombo->addItem(tr("Ruby"), "Ruby");
    m_presetCombo->addItem(tr("Emerald"), "Emerald");
    m_presetCombo->addItem(tr("Jade"), "Jade");
    m_presetCombo->addItem(tr("Glass"), "Glass");
    m_presetCombo->addItem(tr("Plastic Red"), "PlasticRed");
    m_presetCombo->addItem(tr("Plastic Green"), "PlasticGreen");
    m_presetCombo->addItem(tr("Plastic Blue"), "PlasticBlue");
    m_presetCombo->addItem(tr("Plastic White"), "PlasticWhite");
    m_presetCombo->addItem(tr("Rubber Black"), "RubberBlack");
    m_presetCombo->addItem(tr("Rubber Red"), "RubberRed");
    m_presetCombo->addItem(tr("Ceramic"), "Ceramic");
    presetForm->addRow(tr("Preset"), m_presetCombo);
    contentLayout->addWidget(presetGroup);

    // ============================================================
    // Group 2: Material Properties
    // ============================================================
    QGroupBox* propGroup = new QGroupBox(tr("Material Properties"));
    QFormLayout* propForm = new QFormLayout(propGroup);
    propForm->setContentsMargins(4, 4, 4, 4);

    m_materialEnabled = new QCheckBox(tr("Enable Material"));
    propForm->addRow(m_materialEnabled);

    m_colorModeCombo = new QComboBox;
    m_colorModeCombo->addItem(tr("Ambient and Diffuse"), static_cast<int>(osg::Material::AMBIENT_AND_DIFFUSE));
    m_colorModeCombo->addItem(tr("Off"), static_cast<int>(osg::Material::OFF));
    m_colorModeCombo->addItem(tr("Emission"), static_cast<int>(osg::Material::EMISSION));
    m_colorModeCombo->addItem(tr("Ambient"), static_cast<int>(osg::Material::AMBIENT));
    m_colorModeCombo->addItem(tr("Diffuse"), static_cast<int>(osg::Material::DIFFUSE));
    m_colorModeCombo->addItem(tr("Specular"), static_cast<int>(osg::Material::SPECULAR));
    propForm->addRow(tr("Color Mode"), m_colorModeCombo);

    m_ambientColorBtn = new QPushButton(tr("Click to Pick"));
    m_ambientColorBtn->setMinimumHeight(26);
    propForm->addRow(tr("Ambient"), m_ambientColorBtn);

    m_diffuseColorBtn = new QPushButton(tr("Click to Pick"));
    m_diffuseColorBtn->setMinimumHeight(26);
    propForm->addRow(tr("Diffuse"), m_diffuseColorBtn);

    m_specularColorBtn = new QPushButton(tr("Click to Pick"));
    m_specularColorBtn->setMinimumHeight(26);
    propForm->addRow(tr("Specular"), m_specularColorBtn);

    m_emissionColorBtn = new QPushButton(tr("Click to Pick"));
    m_emissionColorBtn->setMinimumHeight(26);
    propForm->addRow(tr("Emission"), m_emissionColorBtn);

    m_shininessSpin = new QDoubleSpinBox;
    m_shininessSpin->setObjectName(QStringLiteral("spinShininess"));
    m_shininessSpin->setRange(0, 128);
    m_shininessSpin->setDecimals(1);
    m_shininessSpin->setSingleStep(1);
    propForm->addRow(tr("Shininess"), m_shininessSpin);

    auto alphaLayout = new QHBoxLayout;
    m_alphaSlider = new QSlider(Qt::Horizontal);
    m_alphaSlider->setRange(0, 100);
    m_alphaSpin = new QDoubleSpinBox;
    m_alphaSpin->setObjectName(QStringLiteral("spinAlpha"));
    m_alphaSpin->setRange(0, 1);
    m_alphaSpin->setDecimals(2);
    m_alphaSpin->setSingleStep(0.01);
    m_alphaSpin->setMinimumWidth(60);
    alphaLayout->addWidget(m_alphaSlider, 1);
    alphaLayout->addWidget(m_alphaSpin);
    propForm->addRow(tr("Alpha"), alphaLayout);

    contentLayout->addWidget(propGroup);

    // ============================================================
    // Group 3: Transparency
    // ============================================================
    QGroupBox* transGroup = new QGroupBox(tr("Transparency"));
    QFormLayout* transForm = new QFormLayout(transGroup);
    transForm->setContentsMargins(4, 4, 4, 4);

    m_blendModeCombo = new QComboBox;
    m_blendModeCombo->addItem(tr("Off"), 0);
    m_blendModeCombo->addItem(tr("Standard Alpha"), 1);
    m_blendModeCombo->addItem(tr("Additive"), 2);
    transForm->addRow(tr("Blend Mode"), m_blendModeCombo);

    m_depthWriteCheck = new QCheckBox(tr("Depth Write"));
    m_depthWriteCheck->setChecked(true);
    transForm->addRow(m_depthWriteCheck);

    contentLayout->addWidget(transGroup);

    // ============================================================
    // Group 4: Rendering Options
    // ============================================================
    QGroupBox* renderGroup = new QGroupBox(tr("Rendering Options"));
    QFormLayout* renderForm = new QFormLayout(renderGroup);
    renderForm->setContentsMargins(4, 4, 4, 4);

    m_cullFaceCombo = new QComboBox;
    m_cullFaceCombo->addItem(tr("Back"), static_cast<int>(osg::CullFace::BACK));
    m_cullFaceCombo->addItem(tr("Off (Two-Sided)"), -1);
    m_cullFaceCombo->addItem(tr("Front"), static_cast<int>(osg::CullFace::FRONT));
    m_cullFaceCombo->addItem(tr("Front and Back"), static_cast<int>(osg::CullFace::FRONT_AND_BACK));
    renderForm->addRow(tr("Cull Face"), m_cullFaceCombo);

    m_shadeModelCombo = new QComboBox;
    m_shadeModelCombo->addItem(tr("Smooth"), static_cast<int>(osg::ShadeModel::SMOOTH));
    m_shadeModelCombo->addItem(tr("Flat"), static_cast<int>(osg::ShadeModel::FLAT));
    renderForm->addRow(tr("Shade Model"), m_shadeModelCombo);

    m_polygonModeCombo = new QComboBox;
    m_polygonModeCombo->addItem(tr("Fill"), static_cast<int>(osg::PolygonMode::FILL));
    m_polygonModeCombo->addItem(tr("Wireframe"), static_cast<int>(osg::PolygonMode::LINE));
    m_polygonModeCombo->addItem(tr("Point"), static_cast<int>(osg::PolygonMode::POINT));
    renderForm->addRow(tr("Polygon Mode"), m_polygonModeCombo);

    m_lineWidthSpin = new QDoubleSpinBox;
    m_lineWidthSpin->setRange(1.0, 10.0);
    m_lineWidthSpin->setDecimals(1);
    m_lineWidthSpin->setSingleStep(0.5);
    m_lineWidthSpin->setValue(1.0);
    renderForm->addRow(tr("Line Width"), m_lineWidthSpin);

    m_pointSizeSpin = new QDoubleSpinBox;
    m_pointSizeSpin->setRange(1.0, 20.0);
    m_pointSizeSpin->setDecimals(1);
    m_pointSizeSpin->setSingleStep(0.5);
    m_pointSizeSpin->setValue(1.0);
    renderForm->addRow(tr("Point Size"), m_pointSizeSpin);

    auto polyOffLayout = new QHBoxLayout;
    m_polyOffsetFactor = new QDoubleSpinBox;
    m_polyOffsetFactor->setRange(-100, 100);
    m_polyOffsetFactor->setDecimals(1);
    m_polyOffsetFactor->setSingleStep(1.0);
    m_polyOffsetFactor->setValue(0.0);
    m_polyOffsetUnits = new QDoubleSpinBox;
    m_polyOffsetUnits->setRange(-100, 100);
    m_polyOffsetUnits->setDecimals(1);
    m_polyOffsetUnits->setSingleStep(1.0);
    m_polyOffsetUnits->setValue(0.0);
    polyOffLayout->addWidget(new QLabel(tr("F:")));
    polyOffLayout->addWidget(m_polyOffsetFactor);
    polyOffLayout->addWidget(new QLabel(tr("U:")));
    polyOffLayout->addWidget(m_polyOffsetUnits);
    renderForm->addRow(tr("Polygon Offset"), polyOffLayout);

    contentLayout->addWidget(renderGroup);

    contentLayout->addStretch();

    m_materialScroll->setWidget(content);
    layout->addWidget(m_materialScroll);

    // ============================================================
    // Connections
    // ============================================================

    // Preset
    connect(m_presetCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        if (m_updatingMaterial || !m_currentNode.valid()) return;
        QString preset = m_presetCombo->currentData().toString();
        if (!preset.isEmpty())
            applyPreset(preset);
    });

    // Enable material
    connect(m_materialEnabled, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_updatingMaterial || !m_currentNode.valid()) return;
        if (!checked)
        {
            osg::StateSet* ss = m_currentNode->getOrCreateStateSet();
            ss->removeAttribute(osg::StateAttribute::MATERIAL);
        }
        else
        {
            applyMaterial();
        }
    });

    // Color mode
    connect(m_colorModeCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        if (!m_updatingMaterial && m_currentNode.valid()) applyMaterial();
    });

    // Shininess
    connect(m_shininessSpin, &QDoubleSpinBox::editingFinished, this, [this]() {
        if (!m_updatingMaterial && m_currentNode.valid()) applyMaterial();
    });

    // Alpha
    connect(m_alphaSlider, &QSlider::sliderReleased, this, [this]() {
        if (!m_updatingMaterial && m_currentNode.valid())
        {
            m_alphaSpin->setValue(m_alphaSlider->value() / 100.0);
            applyMaterial();
        }
    });
    connect(m_alphaSlider, &QSlider::valueChanged, this, [this](int v) {
        if (m_updatingMaterial) return;
        m_updatingMaterial = true;
        m_alphaSpin->setValue(v / 100.0);
        m_updatingMaterial = false;
    });
    connect(m_alphaSpin, &QDoubleSpinBox::editingFinished, this, [this]() {
        if (!m_updatingMaterial && m_currentNode.valid())
        {
            m_alphaSlider->setValue(static_cast<int>(m_alphaSpin->value() * 100));
            applyMaterial();
        }
    });

    // Blend mode
    connect(m_blendModeCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        if (!m_updatingMaterial && m_currentNode.valid()) applyMaterial();
    });

    // Depth write
    connect(m_depthWriteCheck, &QCheckBox::toggled, this, [this]() {
        if (!m_updatingMaterial && m_currentNode.valid()) applyMaterial();
    });

    // Cull face
    connect(m_cullFaceCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        if (!m_updatingMaterial && m_currentNode.valid()) applyMaterial();
    });

    // Shade model
    connect(m_shadeModelCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        if (!m_updatingMaterial && m_currentNode.valid()) applyMaterial();
    });

    // Polygon mode
    connect(m_polygonModeCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        if (!m_updatingMaterial && m_currentNode.valid()) applyMaterial();
    });

    // Line width
    connect(m_lineWidthSpin, &QDoubleSpinBox::editingFinished, this, [this]() {
        if (!m_updatingMaterial && m_currentNode.valid()) applyMaterial();
    });

    // Point size
    connect(m_pointSizeSpin, &QDoubleSpinBox::editingFinished, this, [this]() {
        if (!m_updatingMaterial && m_currentNode.valid()) applyMaterial();
    });

    // Polygon offset
    connect(m_polyOffsetFactor, &QDoubleSpinBox::editingFinished, this, [this]() {
        if (!m_updatingMaterial && m_currentNode.valid()) applyMaterial();
    });
    connect(m_polyOffsetUnits, &QDoubleSpinBox::editingFinished, this, [this]() {
        if (!m_updatingMaterial && m_currentNode.valid()) applyMaterial();
    });

    // Color buttons
    connect(m_ambientColorBtn, &QPushButton::clicked, this, [this]() { onMaterialColorClicked(0); });
    connect(m_diffuseColorBtn, &QPushButton::clicked, this, [this]() { onMaterialColorClicked(1); });
    connect(m_specularColorBtn, &QPushButton::clicked, this, [this]() { onMaterialColorClicked(2); });
    connect(m_emissionColorBtn, &QPushButton::clicked, this, [this]() { onMaterialColorClicked(3); });

    return page;
}

void NodeEditorDock::updateMaterialUI()
{
    osg::Node* node = effectiveNode();
    if (!node) return;

    m_updatingMaterial = true;

    osg::StateSet* ss = node->getOrCreateStateSet();
    osg::Material* mat = dynamic_cast<osg::Material*>(ss->getAttribute(osg::StateAttribute::MATERIAL));

    m_materialEnabled->setChecked(mat != nullptr);
    m_presetCombo->setCurrentIndex(0); // Reset preset to None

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

    // Polygon mode
    m_polygonModeCombo->setCurrentIndex(0); // Fill (default)
    osg::StateAttribute* polyMode = ss->getAttribute(osg::StateAttribute::POLYGONMODE);
    if (polyMode)
    {
        osg::PolygonMode* pm = dynamic_cast<osg::PolygonMode*>(polyMode);
        if (pm)
        {
            osg::PolygonMode::Mode mode = pm->getMode(osg::PolygonMode::FRONT_AND_BACK);
            for (int i = 0; i < m_polygonModeCombo->count(); ++i)
            {
                if (m_polygonModeCombo->itemData(i).toInt() == static_cast<int>(mode))
                {
                    m_polygonModeCombo->setCurrentIndex(i);
                    break;
                }
            }
        }
    }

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

void NodeEditorDock::syncMaterialPreview()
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

void NodeEditorDock::onMaterialColorClicked(int component)
{
    osg::Node* node = effectiveNode();
    if (!node) return;

    osg::StateSet* ss = node->getOrCreateStateSet();
    osg::Material* mat = dynamic_cast<osg::Material*>(ss->getAttribute(osg::StateAttribute::MATERIAL));
    if (!mat)
    {
        // Auto-create material if enabled
        if (m_materialEnabled->isChecked())
        {
            mat = new osg::Material;
            ss->setAttributeAndModes(mat, osg::StateAttribute::ON);
        }
        else
        {
            return;
        }
    }

    osg::Vec4 currentColor;
    switch (component)
    {
    case 0: currentColor = mat->getAmbient(osg::Material::FRONT); break;
    case 1: currentColor = mat->getDiffuse(osg::Material::FRONT); break;
    case 2: currentColor = mat->getSpecular(osg::Material::FRONT); break;
    case 3: currentColor = mat->getEmission(osg::Material::FRONT); break;
    default: return;
    }

    QColor initial = QColor::fromRgbF(
        qBound(0.0, static_cast<double>(currentColor.r()), 1.0),
        qBound(0.0, static_cast<double>(currentColor.g()), 1.0),
        qBound(0.0, static_cast<double>(currentColor.b()), 1.0),
        qBound(0.0, static_cast<double>(currentColor.a()), 1.0));

    QColor selected = QColorDialog::getColor(initial, this, tr("Select Color"), QColorDialog::ShowAlphaChannel);
    if (!selected.isValid()) return;

    osg::Vec4 newColor(selected.redF(), selected.greenF(), selected.blueF(), selected.alphaF());
    osg::Vec4 oldColor = currentColor;

    m_undoStack->push(new MaterialColorCommand(node, component, oldColor, newColor));
    updateMaterialUI();
}

void NodeEditorDock::applyMaterial()
{
    osg::Node* node = effectiveNode();
    if (!node) return;

    // Save old StateSet snapshot for undo
    osg::ref_ptr<osg::StateSet> oldSS = node->getStateSet();
    auto* cmd = new StateSetCommand(node, oldSS.get(), tr("Change Material"));

    // Apply material changes directly
    osg::StateSet* ss = node->getOrCreateStateSet();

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
            if (!v.isValid()) return osg::Vec4(0,0,0,1);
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

    // Polygon mode
    osg::PolygonMode::Mode polyMode = static_cast<osg::PolygonMode::Mode>(m_polygonModeCombo->currentData().toInt());
    osg::PolygonMode* pm = new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK, polyMode);
    ss->setAttributeAndModes(pm, osg::StateAttribute::ON);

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

    // Save new StateSet snapshot and push command
    cmd->setNewStateSet(node->getStateSet());
    m_undoStack->push(cmd);

    syncMaterialPreview();
}

void NodeEditorDock::applyPreset(const QString& presetName)
{
    // Classic material presets: Ambient, Diffuse, Specular, Emission, Shininess, Alpha, BlendMode(0=Off,1=Alpha,2=Additive)
    struct Preset {
        osg::Vec4 ambient, diffuse, specular, emission;
        float shininess;
        float alpha;
        int blendMode;
    };

    static const QHash<QString, Preset> presets = {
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

    auto it = presets.find(presetName);
    if (it == presets.end()) return;

    const Preset& p = it.value();

    // Enable material first
    m_materialEnabled->setChecked(true);

    // Set color mode to OFF (use material colors)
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

    // Apply to the node's StateSet
    applyMaterial();
}

