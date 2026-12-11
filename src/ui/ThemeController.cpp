#include "ui/ThemeController.h"

#include "ui/ThemeIcons.h"
#include "ui/WindowChrome.h"

#include <QAction>
#include <QApplication>
#include <QDockWidget>
#include <QFile>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPixmap>
#include <QStyleHints>
#include <QSvgRenderer>
#include <QVariant>
#include <QWidget>

ThemeController::ThemeController(QWidget* hostWindow, QObject* parent)
    : QObject(parent)
    , m_hostWindow(hostWindow)
{
}

void ThemeController::loadStyleSheet(const QString& path)
{
    QFile file(path);
    if (!file.open(QFile::ReadOnly | QFile::Text))
        return;

    qApp->setStyleSheet(QString::fromUtf8(file.readAll()));
    file.close();
}

QString ThemeController::styleSheetPath(Theme theme)
{
    switch (theme)
    {
    case Dark:      return QStringLiteral(":/style/dark.qss");
    case Light:     return QStringLiteral(":/style/light.qss");
    case Nord:      return QStringLiteral(":/style/nord.qss");
    case Solarized: return QStringLiteral(":/style/solarized.qss");
    default:        return QStringLiteral(":/style/dark.qss");
    }
}

QColor ThemeController::accentColor(Theme theme)
{
    switch (theme)
    {
    case Dark:      return QColor(0x5b, 0x9d, 0xff);
    case Light:     return QColor(0x2f, 0x6f, 0xed);
    case Nord:      return QColor(0x88, 0xc0, 0xd0);
    case Solarized: return QColor(0x26, 0x8b, 0xd2);
    default:        return QColor(0x5b, 0x9d, 0xff);
    }
}

QColor ThemeController::iconColor(Theme theme)
{
    // 图标前景色：与各主题正文色同族但略提亮，保证小尺寸下仍清晰
    switch (theme)
    {
    case Dark:      return QColor(0xd0, 0xd7, 0xe4);
    case Light:     return QColor(0x3f, 0x48, 0x59);
    case Nord:      return QColor(0xd8, 0xde, 0xe9);
    case Solarized: return QColor(0x9f, 0xb0, 0xb0);
    default:        return QColor(0xd0, 0xd7, 0xe4);
    }
}

void ThemeController::setTheme(Theme theme)
{
    m_theme = theme;
    loadStyleSheet(styleSheetPath(theme));

    // 图标跟随主题前景色重新着色（菜单/工具栏/停靠面板标题）
    ThemeIcons::setForeground(iconColor(theme));
    refreshThemedIcons(m_hostWindow);

    updateWindowIcon();
    applyWindowChrome();

    emit themeChanged(theme);
}

void ThemeController::reapplyWindowChrome()
{
    applyWindowChrome();
}

void ThemeController::setThemedIcon(QAction* action, const QString& resourcePath)
{
    if (!action)
        return;
    action->setProperty("themeIconPath", resourcePath);
    action->setIcon(ThemeIcons::icon(resourcePath));
}

void ThemeController::setThemedIcon(QMenu* menu, const QString& resourcePath)
{
    if (!menu)
        return;
    menu->setProperty("themeIconPath", resourcePath);
    menu->setIcon(ThemeIcons::icon(resourcePath));
}

void ThemeController::setThemedIcon(QDockWidget* dock, const QString& resourcePath)
{
    if (!dock)
        return;
    dock->setProperty("themeIconPath", resourcePath);
    dock->setWindowIcon(ThemeIcons::icon(resourcePath));
}

void ThemeController::refreshThemedIcons(QWidget* root)
{
    // 所有图标都通过 setThemedIcon 登记资源路径，这里按属性遍历刷新，
    // 新增图标只要走 setThemedIcon 就不会漏掉主题切换
    if (!root)
        return;

    const auto reapply = [](QObject* object, const QIcon& icon) {
        if (auto* action = qobject_cast<QAction*>(object))
            action->setIcon(icon);
        else if (auto* menu = qobject_cast<QMenu*>(object))
            menu->setIcon(icon);
        else if (auto* dock = qobject_cast<QDockWidget*>(object))
            dock->setWindowIcon(icon);
        else if (auto* label = qobject_cast<QLabel*>(object))
            label->setPixmap(icon.pixmap(QSize(28, 28)));
    };

    for (QObject* object : root->findChildren<QObject*>())
    {
        const QVariant path = object->property("themeIconPath");
        if (!path.isValid())
            continue;
        // 可选 themeIconColor：空状态等场景用固定弱化色，而不是主题前景色
        const QString colorName = object->property("themeIconColor").toString();
        const QIcon icon = colorName.isEmpty()
                               ? ThemeIcons::icon(path.toString())
                               : ThemeIcons::icon(path.toString(), QColor(colorName));
        if (icon.isNull())
            continue;
        reapply(object, icon);
    }
}

void ThemeController::updateWindowIcon()
{
    // 读取 SVG 模板，把颜色占位符替换为当前主题的强调色
    QFile svgFile(QStringLiteral(":/icons/app-icon.svg"));
    if (!svgFile.open(QIODevice::ReadOnly | QIODevice::Text))
        return;

    QString svgContent = QString::fromUtf8(svgFile.readAll());
    svgFile.close();
    svgContent.replace("__THEME_COLOR__", accentColor(m_theme).name());

    // 渲染多个尺寸，保证任务栏/标题栏缩放后依然清晰
    QSvgRenderer renderer(svgContent.toUtf8());
    if (!renderer.isValid())
        return;

    QPixmap basePixmap(256, 256);
    basePixmap.fill(Qt::transparent);
    QPainter painter(&basePixmap);
    renderer.render(&painter);
    painter.end();

    QIcon icon;
    icon.addPixmap(basePixmap.scaled(16, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    icon.addPixmap(basePixmap.scaled(24, 24, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    icon.addPixmap(basePixmap.scaled(32, 32, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    icon.addPixmap(basePixmap.scaled(48, 48, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    icon.addPixmap(basePixmap.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    icon.addPixmap(basePixmap.scaled(128, 128, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    icon.addPixmap(basePixmap);

    if (m_hostWindow)
        m_hostWindow->setWindowIcon(icon);
}

void ThemeController::applyWindowChrome()
{
    if (!m_hostWindow)
        return;

#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    // 平台层配色方案：Windows 据此把系统标题栏（包括对话框）切成深/浅色，
    // 比逐个窗口调 DWM 更彻底（对话框自身不持有 DWM 调用）。
    if (QStyleHints* hints = QGuiApplication::styleHints())
        hints->setColorScheme(m_theme == Light ? Qt::ColorScheme::Light
                                               : Qt::ColorScheme::Dark);
#endif
#ifdef Q_OS_WIN
    // Light 主题保持系统浅色标题栏，其余主题使用沉浸式深色标题栏
    WindowChrome::applyDarkTitleBar(m_hostWindow, m_theme != Light);
#endif
}
