#include "ui/SectionDock.h"
#include "render/OSGWidget.h"

#include <QVBoxLayout>
#include <QFormLayout>
#include <QGroupBox>
#include <QCheckBox>
#include <QComboBox>
#include <QSlider>
#include <QLabel>
#include <QEvent>

SectionDock::SectionDock(OSGWidget* osgWidget, QWidget* parent)
    : QDockWidget(tr("Section Plane"), parent)
    , m_osgWidget(osgWidget)
{
    setObjectName(QStringLiteral("sectionDock"));
    buildUi();
}

void SectionDock::setSectionEnabled(bool enabled)
{
    // setChecked 会发出 toggled，复用 buildUi 里已接好的 apply 链路；
    // 语言切换会重建面板，因此控件指针要判空
    if (m_enableCheck && m_enableCheck->isChecked() != enabled)
        m_enableCheck->setChecked(enabled);
}

void SectionDock::changeEvent(QEvent* event)
{
    if (event && event->type() == QEvent::LanguageChange)
    {
        const QString title = tr("Section Plane");
        setWindowTitle(title);
        // Panels 菜单项文本跟随 Dock 标题
        toggleViewAction()->setText(title);
        buildUi();   // setWidget() 会删除旧面板，控件指针全部重建
    }
    QDockWidget::changeEvent(event);
}

void SectionDock::buildUi()
{
    auto* container = new QWidget;
    auto* mainLayout = new QVBoxLayout(container);
    mainLayout->setSpacing(6);
    mainLayout->setContentsMargins(6, 6, 6, 6);

    auto* grp = new QGroupBox(tr("Clipping"), container);
    auto* form = new QFormLayout(grp);
    form->setSpacing(6);
    form->setContentsMargins(6, 4, 6, 6);

    m_enableCheck = new QCheckBox(tr("Enable"), grp);
    m_enableCheck->setChecked(m_osgWidget && m_osgWidget->isSectionEnabled());
    form->addRow(m_enableCheck);

    m_axisCombo = new QComboBox(grp);
    m_axisCombo->addItem(tr("X axis"));
    m_axisCombo->addItem(tr("Y axis"));
    m_axisCombo->addItem(tr("Z axis"));
    if (m_osgWidget)
        m_axisCombo->setCurrentIndex(static_cast<int>(m_osgWidget->sectionAxis()));
    form->addRow(tr("Axis:"), m_axisCombo);

    m_offsetSlider = new QSlider(Qt::Horizontal, grp);
    m_offsetSlider->setRange(0, 1000);
    m_offsetSlider->setValue(static_cast<int>((m_osgWidget ? m_osgWidget->sectionOffset() : 0.5) * 1000.0));
    form->addRow(tr("Position:"), m_offsetSlider);

    m_valueLabel = new QLabel(grp);
    form->addRow(tr("Plane:"), m_valueLabel);

    m_flipCheck = new QCheckBox(tr("Flip side"), grp);
    m_flipCheck->setChecked(m_osgWidget && m_osgWidget->isSectionFlipped());
    form->addRow(m_flipCheck);

    mainLayout->addWidget(grp);

    auto* hint = new QLabel(tr("The part of the model on the normal side is kept."), container);
    hint->setWordWrap(true);
    mainLayout->addWidget(hint);

    mainLayout->addStretch();
    setWidget(container);   // takes ownership and deletes the previous widget

    // 未启用剖切时其余控件保持可用：先关掉再调参数也常见，只是不生效
    auto applyEnabled = [this](bool on) {
        if (m_osgWidget)
            m_osgWidget->setSectionEnabled(on);
        if (m_axisCombo)    m_axisCombo->setEnabled(on);
        if (m_offsetSlider) m_offsetSlider->setEnabled(on);
        if (m_flipCheck)    m_flipCheck->setEnabled(on);
        updateValueLabel();
    };

    connect(m_enableCheck, &QCheckBox::toggled, this, applyEnabled);

    connect(m_axisCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (m_osgWidget)
            m_osgWidget->setSectionAxis(static_cast<OSGWidget::SectionAxis>(index));
        updateValueLabel();
    });

    connect(m_offsetSlider, &QSlider::valueChanged, this, [this](int value) {
        if (m_osgWidget)
            m_osgWidget->setSectionOffset(value / 1000.0);
        updateValueLabel();
    });

    connect(m_flipCheck, &QCheckBox::toggled, this, [this](bool flipped) {
        if (m_osgWidget)
            m_osgWidget->setSectionFlipped(flipped);
    });

    // 重建面板时同步一次控件可用状态，避免语言切换后开关与滑杆不一致
    applyEnabled(m_enableCheck->isChecked());
}

void SectionDock::updateValueLabel()
{
    if (!m_valueLabel)
        return;

    double value = 0.0;
    if (m_osgWidget && m_osgWidget->sectionPlanePosition(&value))
        m_valueLabel->setText(QString::number(value, 'f', 3));
    else
        m_valueLabel->setText(QStringLiteral("--"));
}
