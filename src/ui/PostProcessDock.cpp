#include "ui/PostProcessDock.h"
#include "render/OSGWidget.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGroupBox>
#include <QCheckBox>
#include <QSlider>
#include <QLabel>
#include <QScrollArea>
#include <QEvent>

using E = PostProcessManager::Effect;

PostProcessDock::PostProcessDock(PostProcessManager* mgr, OSGWidget* osgWidget, QWidget* parent)
    : QDockWidget(tr("Post-Process Filters"), parent)
    , m_mgr(mgr)
    , m_osgWidget(osgWidget)
{
    buildUi();
}

void PostProcessDock::changeEvent(QEvent* event)
{
    if (event && event->type() == QEvent::LanguageChange)
    {
        const QString title = tr("Post-Process Filters");
        setWindowTitle(title);
        // View 菜单项文本跟随 Dock 标题
        toggleViewAction()->setText(title);
        for (auto& r : m_rows) r = {};
        buildUi();
    }
    QDockWidget::changeEvent(event);
}

void PostProcessDock::buildUi()
{
    auto* scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);

    auto* container = new QWidget;
    auto* mainLayout = new QVBoxLayout(container);
    mainLayout->setSpacing(6);
    mainLayout->setContentsMargins(6, 6, 6, 6);

    // ---- 风格化 Stylize ----
    auto* grpStyle = new QGroupBox(tr("Stylize"));
    auto* layStyle = new QVBoxLayout(grpStyle);
    layStyle->setSpacing(2);
    layStyle->setContentsMargins(6, 4, 6, 6);
    addEffectRow(layStyle, E::EdgeDetection,       tr("Edge Detection"),  tr("Threshold"), 0.55f);
    addEffectRow(layStyle, E::SSAO,                tr("Ambient Occlusion"), tr("Radius"), 0.5f, tr("Strength"), 0.8f);
    addEffectRow(layStyle, E::Bloom,               tr("Bloom"),           tr("Threshold"), 0.7f, tr("Strength"), 0.5f);
    addEffectRow(layStyle, E::InkWash,             tr("Ink Wash"),        tr("Strength"),  0.7f);
    addEffectRow(layStyle, E::OilPainting,         tr("Oil Painting"),    tr("Strength"),  0.6f);
    addEffectRow(layStyle, E::Cyberpunk,           tr("Cyberpunk"),       tr("Strength"),  0.7f);
    mainLayout->addWidget(grpStyle);

    // ---- 色彩 Color ----
    auto* grpColor = new QGroupBox(tr("Color"));
    auto* layColor = new QVBoxLayout(grpColor);
    layColor->setSpacing(2);
    layColor->setContentsMargins(6, 4, 6, 6);
    addEffectRow(layColor, E::Grayscale,           tr("Grayscale"),       tr("Strength"),  1.0f);
    addEffectRow(layColor, E::Sepia,               tr("Sepia"),           tr("Strength"),  0.8f);
    addEffectRow(layColor, E::Desaturate,          tr("Desaturate"),      tr("Amount"),    0.5f);
    addEffectRow(layColor, E::Invert,              tr("Invert"),          tr("Strength"),  1.0f);
    addEffectRow(layColor, E::CoolTone,            tr("Cool Tone"),       tr("Strength"),  0.5f);
    addEffectRow(layColor, E::WarmTone,            tr("Warm Tone"),       tr("Strength"),  0.5f);
    addEffectRow(layColor, E::HighContrast,        tr("High Contrast"),   tr("Contrast"),  0.5f);
    addEffectRow(layColor, E::ColorCorrection,     tr("Color Correction"), tr("Brightness"), 0.5f, tr("Saturation"), 0.5f);
    mainLayout->addWidget(grpColor);

    // ---- 镜头/胶片 Lens & Film ----
    auto* grpLens = new QGroupBox(tr("Lens & Film"));
    auto* layLens = new QVBoxLayout(grpLens);
    layLens->setSpacing(2);
    layLens->setContentsMargins(6, 4, 6, 6);
    addEffectRow(layLens, E::FilmStyle,            tr("Film Style"),      tr("Strength"),  0.7f);
    addEffectRow(layLens, E::ChromaticAberration,  tr("Chromatic Aberration"), tr("Strength"), 0.5f);
    addEffectRow(layLens, E::ColorSplit,           tr("Color Split"),     tr("Strength"),  0.3f);
    addEffectRow(layLens, E::FilmGrain,            tr("Film Grain"),      tr("Strength"),  0.3f);
    addEffectRow(layLens, E::MotionBlur,           tr("Motion Blur"),     tr("Strength"),  0.5f);
    addEffectRow(layLens, E::HDRTonemap,           tr("HDR Tonemap"),     tr("Exposure"),  0.5f);
    mainLayout->addWidget(grpLens);

    // ---- 特殊视觉 Vision ----
    auto* grpVision = new QGroupBox(tr("Vision"));
    auto* layVision = new QVBoxLayout(grpVision);
    layVision->setSpacing(2);
    layVision->setContentsMargins(6, 4, 6, 6);
    addEffectRow(layVision, E::NightVision,        tr("Night Vision"),    tr("Strength"),  0.8f);
    addEffectRow(layVision, E::ThermalImaging,     tr("Thermal Imaging"), tr("Strength"),  0.8f);
    mainLayout->addWidget(grpVision);

    mainLayout->addStretch();
    scroll->setWidget(container);
    setWidget(scroll); // takes ownership and deletes the previous widget
    m_initialized = true;
}

void PostProcessDock::addEffectRow(QVBoxLayout* layout,
                                   PostProcessManager::Effect e,
                                   const QString& name,
                                   const QString& p0Label, float p0def,
                                   const QString& p1Label, float p1def)
{
    if (!m_mgr)
        return;

    const int idx = static_cast<int>(e);

    // 首次构建时把默认参数写进管理器，语言切换重建时可读回当前值
    if (!m_initialized)
    {
        m_mgr->setEffectParam0(e, p0def);
        m_mgr->setEffectParam1(e, p1def);
    }
    const float v0 = m_initialized ? m_mgr->effectParam0(e) : p0def;
    const float v1 = m_initialized ? m_mgr->effectParam1(e) : p1def;

    auto* box = new QGroupBox(name);
    auto* boxLayout = new QVBoxLayout(box);
    boxLayout->setSpacing(3);
    boxLayout->setContentsMargins(8, 4, 8, 6);

    auto& row = m_rows[idx];

    row.check = new QCheckBox(tr("Enable"));
    row.check->setChecked(m_mgr->isEffectEnabled(e));
    boxLayout->addWidget(row.check);

    if (!p0Label.isEmpty())
    {
        auto* hbox = new QHBoxLayout;
        auto* lbl = new QLabel(p0Label + ":");
        lbl->setFixedWidth(80);
        row.slider0 = new QSlider(Qt::Horizontal);
        row.slider0->setRange(0, 100);
        row.slider0->setValue(static_cast<int>(v0 * 100));
        row.slider0->setEnabled(row.check->isChecked());
        row.label0 = new QLabel(QString::number(v0, 'f', 2));
        row.label0->setFixedWidth(36);
        hbox->addWidget(lbl);
        hbox->addWidget(row.slider0);
        hbox->addWidget(row.label0);
        boxLayout->addLayout(hbox);
    }

    if (!p1Label.isEmpty())
    {
        auto* hbox = new QHBoxLayout;
        auto* lbl = new QLabel(p1Label + ":");
        lbl->setFixedWidth(80);
        row.slider1 = new QSlider(Qt::Horizontal);
        row.slider1->setRange(0, 100);
        row.slider1->setValue(static_cast<int>(v1 * 100));
        row.slider1->setEnabled(row.check->isChecked());
        row.label1 = new QLabel(QString::number(v1, 'f', 2));
        row.label1->setFixedWidth(36);
        hbox->addWidget(lbl);
        hbox->addWidget(row.slider1);
        hbox->addWidget(row.label1);
        boxLayout->addLayout(hbox);
    }

    layout->addWidget(box);

    connect(row.check, &QCheckBox::toggled, this, [this, e, idx](bool on) {
        m_mgr->setEffectEnabled(e, on);
        auto& r = m_rows[idx];
        if (r.slider0) r.slider0->setEnabled(on);
        if (r.slider1) r.slider1->setEnabled(on);
        if (m_osgWidget)
            m_osgWidget->forcePostProcessRefresh();
    });

    if (row.slider0)
    {
        connect(row.slider0, &QSlider::valueChanged, this, [this, e, idx](int v) {
            const float f = v / 100.0f;
            m_mgr->setEffectParam0(e, f);
            if (m_rows[idx].label0)
                m_rows[idx].label0->setText(QString::number(f, 'f', 2));
            if (m_osgWidget && m_rows[idx].check && m_rows[idx].check->isChecked())
                m_osgWidget->update();
        });
    }

    if (row.slider1)
    {
        connect(row.slider1, &QSlider::valueChanged, this, [this, e, idx](int v) {
            const float f = v / 100.0f;
            m_mgr->setEffectParam1(e, f);
            if (m_rows[idx].label1)
                m_rows[idx].label1->setText(QString::number(f, 'f', 2));
            if (m_osgWidget && m_rows[idx].check && m_rows[idx].check->isChecked())
                m_osgWidget->update();
        });
    }
}
