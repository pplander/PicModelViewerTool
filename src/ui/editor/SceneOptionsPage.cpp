#include "ui/editor/SceneOptionsPage.h"
#include "ui/editor/NodeEditorContext.h"
#include "render/OSGWidget.h"

#include <QColorDialog>
#include <QCoreApplication>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

// Scene 页：场景级渲染状态（光照开关、双面光照、光源颜色与位置、背景色）。
// 这些开关不属于任何节点，因此该页始终可用，改动也直接写回 OSGWidget、
// 不进撤销栈。
//
// 文案统一用 QCoreApplication::translate("NodeEditorDock", ...) 直接包裹：
// lupdate 只识别 tr()/QCoreApplication::translate() 这类标准调用，曾经用
// 自定义包装函数转发后，这批字符串从未被采集，.ts 里只剩 vanished 僵尸
// 条目，lrelease 不会编译，界面就一直是英文。

SceneOptionsPage::SceneOptionsPage(NodeEditorContext* ctx, QWidget* parent)
    : QWidget(parent)
    , m_ctx(ctx)
{
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    // Light settings group
    QGroupBox* lightGroup = new QGroupBox(QCoreApplication::translate("NodeEditorDock", "Light Settings"));
    QVBoxLayout* lightLayout = new QVBoxLayout(lightGroup);

    m_lightEnabledCheck = new QCheckBox(QCoreApplication::translate("NodeEditorDock", "Enable Lighting"));
    m_lightEnabledCheck->setObjectName(QStringLiteral("chkLightEnabled"));
    m_lightEnabledCheck->setChecked(true);
    connect(m_lightEnabledCheck, &QCheckBox::stateChanged, this, [this](int state) {
        if (m_updatingScene || !m_ctx->view) return;
        m_ctx->view->setLightEnabled(state == Qt::Checked);
    });
    lightLayout->addWidget(m_lightEnabledCheck);

    m_sceneTwoSidedCheck = new QCheckBox(QCoreApplication::translate("NodeEditorDock", "Two-sided Lighting"));
    m_sceneTwoSidedCheck->setObjectName(QStringLiteral("chkTwoSided"));
    m_sceneTwoSidedCheck->setChecked(true);
    connect(m_sceneTwoSidedCheck, &QCheckBox::stateChanged, this, [this](int state) {
        if (m_updatingScene || !m_ctx->view) return;
        m_ctx->view->setTwoSidedLighting(state == Qt::Checked);
    });
    lightLayout->addWidget(m_sceneTwoSidedCheck);

    // Light colors
    QFormLayout* colorLayout = new QFormLayout();

    m_lightAmbientBtn = new QPushButton;
    m_lightAmbientBtn->setObjectName(QStringLiteral("btnLightAmbient"));
    m_lightAmbientBtn->setMinimumHeight(26);
    connect(m_lightAmbientBtn, &QPushButton::clicked, this, [this]() {
        if (m_updatingScene || !m_ctx->view) return;
        osg::Vec4 c = m_ctx->view->ambientColor();
        QColor color = QColorDialog::getColor(QColor(int(c.r()*255), int(c.g()*255), int(c.b()*255)), this, QCoreApplication::translate("NodeEditorDock", "Select Ambient Color"));
        if (color.isValid())
        {
            m_ctx->view->setAmbientColor(osg::Vec4(color.redF(), color.greenF(), color.blueF(), 1.0f));
            setLightColorButton(m_lightAmbientBtn, color);
        }
    });
    colorLayout->addRow(QCoreApplication::translate("NodeEditorDock", "Ambient:"), m_lightAmbientBtn);

    m_lightDiffuseBtn = new QPushButton;
    m_lightDiffuseBtn->setObjectName(QStringLiteral("btnLightDiffuse"));
    m_lightDiffuseBtn->setMinimumHeight(26);
    connect(m_lightDiffuseBtn, &QPushButton::clicked, this, [this]() {
        if (m_updatingScene || !m_ctx->view) return;
        osg::Vec4 c = m_ctx->view->diffuseColor();
        QColor color = QColorDialog::getColor(QColor(int(c.r()*255), int(c.g()*255), int(c.b()*255)), this, QCoreApplication::translate("NodeEditorDock", "Select Diffuse Color"));
        if (color.isValid())
        {
            m_ctx->view->setDiffuseColor(osg::Vec4(color.redF(), color.greenF(), color.blueF(), 1.0f));
            setLightColorButton(m_lightDiffuseBtn, color);
        }
    });
    colorLayout->addRow(QCoreApplication::translate("NodeEditorDock", "Diffuse:"), m_lightDiffuseBtn);

    m_lightSpecularBtn = new QPushButton;
    m_lightSpecularBtn->setObjectName(QStringLiteral("btnLightSpecular"));
    m_lightSpecularBtn->setMinimumHeight(26);
    connect(m_lightSpecularBtn, &QPushButton::clicked, this, [this]() {
        if (m_updatingScene || !m_ctx->view) return;
        osg::Vec4 c = m_ctx->view->specularColor();
        QColor color = QColorDialog::getColor(QColor(int(c.r()*255), int(c.g()*255), int(c.b()*255)), this, QCoreApplication::translate("NodeEditorDock", "Select Specular Color"));
        if (color.isValid())
        {
            m_ctx->view->setSpecularColor(osg::Vec4(color.redF(), color.greenF(), color.blueF(), 1.0f));
            setLightColorButton(m_lightSpecularBtn, color);
        }
    });
    colorLayout->addRow(QCoreApplication::translate("NodeEditorDock", "Specular:"), m_lightSpecularBtn);

    lightLayout->addLayout(colorLayout);

    // Light position
    QGroupBox* posGroup = new QGroupBox(QCoreApplication::translate("NodeEditorDock", "Light Position"));
    QFormLayout* posLayout = new QFormLayout(posGroup);

    m_lightPosX = new QDoubleSpinBox;
    m_lightPosX->setObjectName(QStringLiteral("spinLightPosX"));
    m_lightPosX->setRange(-100, 100); m_lightPosX->setSingleStep(0.1); m_lightPosX->setValue(1.0);
    m_lightPosY = new QDoubleSpinBox;
    m_lightPosY->setObjectName(QStringLiteral("spinLightPosY"));
    m_lightPosY->setRange(-100, 100); m_lightPosY->setSingleStep(0.1); m_lightPosY->setValue(1.0);
    m_lightPosZ = new QDoubleSpinBox;
    m_lightPosZ->setObjectName(QStringLiteral("spinLightPosZ"));
    m_lightPosZ->setRange(-100, 100); m_lightPosZ->setSingleStep(0.1); m_lightPosZ->setValue(1.0);

    auto onLightPosChanged = [this]() {
        if (m_updatingScene || !m_ctx->view) return;
        m_ctx->view->setLightPosition(osg::Vec4(
            m_lightPosX->value(), m_lightPosY->value(), m_lightPosZ->value(), 0.0f));
    };
    connect(m_lightPosX, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, onLightPosChanged);
    connect(m_lightPosY, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, onLightPosChanged);
    connect(m_lightPosZ, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, onLightPosChanged);

    posLayout->addRow("X:", m_lightPosX);
    posLayout->addRow("Y:", m_lightPosY);
    posLayout->addRow("Z:", m_lightPosZ);

    lightLayout->addWidget(posGroup);
    layout->addWidget(lightGroup);

    // Background color
    QGroupBox* bgGroup = new QGroupBox(QCoreApplication::translate("NodeEditorDock", "Background"));
    QHBoxLayout* bgLayout = new QHBoxLayout(bgGroup);
    m_bgColorBtn = new QPushButton;
    m_bgColorBtn->setObjectName(QStringLiteral("btnBackgroundColor"));
    m_bgColorBtn->setMinimumHeight(26);
    connect(m_bgColorBtn, &QPushButton::clicked, this, [this]() {
        if (m_updatingScene || !m_ctx->view) return;
        osg::Vec4 c = m_ctx->view->backgroundColor();
        QColor color = QColorDialog::getColor(QColor(int(c.r()*255), int(c.g()*255), int(c.b()*255)), this, QCoreApplication::translate("NodeEditorDock", "Select Background Color"));
        if (color.isValid())
        {
            m_ctx->view->setBackgroundColor(osg::Vec4(color.redF(), color.greenF(), color.blueF(), 1.0f));
            setLightColorButton(m_bgColorBtn, color);
        }
    });
    bgLayout->addWidget(new QLabel(QCoreApplication::translate("NodeEditorDock", "Color:")));
    bgLayout->addWidget(m_bgColorBtn);
    bgLayout->addStretch();
    layout->addWidget(bgGroup);

    layout->addStretch();
}

void SceneOptionsPage::sync()
{
    if (!m_ctx->view) return;

    m_updatingScene = true;

    m_lightEnabledCheck->setChecked(m_ctx->view->isLightEnabled());
    m_sceneTwoSidedCheck->setChecked(m_ctx->view->isTwoSidedLighting());

    osg::Vec4 ambient = m_ctx->view->ambientColor();
    osg::Vec4 diffuse = m_ctx->view->diffuseColor();
    osg::Vec4 specular = m_ctx->view->specularColor();
    osg::Vec4 bg = m_ctx->view->backgroundColor();

    setLightColorButton(m_lightAmbientBtn, QColor(int(ambient.r()*255), int(ambient.g()*255), int(ambient.b()*255)));
    setLightColorButton(m_lightDiffuseBtn, QColor(int(diffuse.r()*255), int(diffuse.g()*255), int(diffuse.b()*255)));
    setLightColorButton(m_lightSpecularBtn, QColor(int(specular.r()*255), int(specular.g()*255), int(specular.b()*255)));
    setLightColorButton(m_bgColorBtn, QColor(int(bg.r()*255), int(bg.g()*255), int(bg.b()*255)));

    osg::Vec4 pos = m_ctx->view->lightPosition();
    m_lightPosX->setValue(pos.x());
    m_lightPosY->setValue(pos.y());
    m_lightPosZ->setValue(pos.z());

    m_updatingScene = false;
}

void SceneOptionsPage::setLightColorButton(QPushButton* btn, const QColor& color)
{
    // Widget-level stylesheet takes priority over application-level QSS theme
    QString textColor = (color.red() + color.green() + color.blue()) / 3 < 128 ? "white" : "black";
    btn->setStyleSheet(
        QString("QPushButton { background-color: %1; color: %2; "
                "border: 1px solid #666; border-radius: 3px; padding: 2px 6px; }"
                "QPushButton:hover { border: 2px solid #aaa; }")
            .arg(color.name(QColor::HexArgb), textColor));
    btn->setText(QString("%1, %2, %3").arg(color.red()).arg(color.green()).arg(color.blue()));
}
