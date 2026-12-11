#include "ui/RenderOptionsBinder.h"

#include "render/OSGWidget.h"
#include "ui/ThemeController.h"

#include <QAction>
#include <QCoreApplication>
#include <QMenu>
#include <QSignalBlocker>

namespace
{
// 复用 MainWindow 上下文里已有的翻译条目（菜单文案原本写在 MainWindowMenu.cpp）
QString trMain(const char* text)
{
    return QCoreApplication::translate("MainWindow", text);
}
} // namespace

RenderOptionsBinder::RenderOptionsBinder(OSGWidget* view, QMenu* menu, QObject* parent)
    : QObject(parent)
    , m_view(view)
    , m_menu(menu)
{
    if (!m_menu)
        return;

    m_menu->setTitle(trMain("Render Options"));
    ThemeController::setThemedIcon(m_menu, QStringLiteral(":/icons/render-options.svg"));

    m_lighting = createToggle(QStringLiteral("actLighting"),
                              trMain("Lighting (L)"),
                              QStringLiteral(":/icons/light.svg"),
                              trMain("Toggle scene lighting"));
    m_textures = createToggle(QStringLiteral("actTextures"),
                              trMain("Textures (T)"),
                              QStringLiteral(":/icons/handler-texture.svg"),
                              trMain("Toggle model textures"));
    m_backface = createToggle(QStringLiteral("actBackfaceDrawing"),
                              trMain("Backface Drawing (B)"),
                              QStringLiteral(":/icons/backface.svg"),
                              trMain("Draw both sides of surfaces (off = cull back faces)"));

    m_menu->addSeparator();

    m_offscreen = createToggle(QStringLiteral("actOffscreenFramebuffer"),
                               trMain("Offscreen Framebuffer (E)"),
                               QStringLiteral(":/icons/framebuffer.svg"),
                               trMain("Render through the offscreen RTT framebuffer instead of drawing directly"));

    if (!m_view)
        return;

    // 菜单勾选 → 视图；视图状态变化 → 勾选（用 QSignalBlocker 防止回环）
    connect(m_lighting, &QAction::toggled, m_view, &OSGWidget::setLightEnabled);
    connect(m_view, &OSGWidget::lightEnabledChanged, this, [this](bool enabled) {
        const QSignalBlocker blocker(m_lighting);
        m_lighting->setChecked(enabled);
    });

    connect(m_textures, &QAction::toggled, m_view, &OSGWidget::setTextureEnabled);
    connect(m_view, &OSGWidget::textureEnabledChanged, this, [this](bool enabled) {
        const QSignalBlocker blocker(m_textures);
        m_textures->setChecked(enabled);
    });

    connect(m_backface, &QAction::toggled, m_view, &OSGWidget::setBackfaceDrawingEnabled);
    connect(m_view, &OSGWidget::backfaceDrawingEnabledChanged, this, [this](bool enabled) {
        const QSignalBlocker blocker(m_backface);
        m_backface->setChecked(enabled);
    });

    connect(m_offscreen, &QAction::toggled, m_view, &OSGWidget::setOffscreenFramebufferEnabled);
    connect(m_view, &OSGWidget::offscreenFramebufferChanged, this, [this](bool enabled) {
        const QSignalBlocker blocker(m_offscreen);
        m_offscreen->setChecked(enabled);
    });
}

QAction* RenderOptionsBinder::createToggle(const QString& objectName, const QString& text,
                                          const QString& iconPath, const QString& statusTip)
{
    QAction* action = new QAction(text, this);
    action->setObjectName(objectName);
    ThemeController::setThemedIcon(action, iconPath);
    action->setCheckable(true);
    action->setChecked(true);
    action->setStatusTip(statusTip);
    m_menu->addAction(action);
    return action;
}

void RenderOptionsBinder::retranslate()
{
    if (m_menu)
        m_menu->setTitle(trMain("Render Options"));

    if (m_lighting)
    {
        m_lighting->setText(trMain("Lighting (L)"));
        m_lighting->setStatusTip(trMain("Toggle scene lighting"));
    }
    if (m_textures)
    {
        m_textures->setText(trMain("Textures (T)"));
        m_textures->setStatusTip(trMain("Toggle model textures"));
    }
    if (m_backface)
    {
        m_backface->setText(trMain("Backface Drawing (B)"));
        m_backface->setStatusTip(trMain("Draw both sides of surfaces (off = cull back faces)"));
    }
    if (m_offscreen)
    {
        m_offscreen->setText(trMain("Offscreen Framebuffer (E)"));
        m_offscreen->setStatusTip(trMain("Render through the offscreen RTT framebuffer instead of drawing directly"));
    }
}
