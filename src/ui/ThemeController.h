#pragma once

#include <QColor>
#include <QObject>
#include <QString>

class QAction;
class QDockWidget;
class QMenu;
class QWidget;

// 主题控制器：样式表、图标着色、应用图标与原生标题栏配色都集中在这里。
// MainWindow 只负责把主题变化反映到 3D 视口背景、欢迎页强调色与菜单勾选上。
class ThemeController : public QObject
{
    Q_OBJECT

public:
    enum Theme
    {
        Dark = 0,
        Light,
        Nord,
        Solarized
    };
    Q_ENUM(Theme)

    explicit ThemeController(QWidget* hostWindow, QObject* parent = nullptr);

    Theme theme() const { return m_theme; }
    void setTheme(Theme theme);

    // 原生标题栏配色在窗口真正显示后设置才稳定生效
    void reapplyWindowChrome();

    static QString styleSheetPath(Theme theme);
    static QColor  accentColor(Theme theme);
    static QColor  iconColor(Theme theme);

    // 主题化图标：只记录资源路径与控件，切换主题时统一按前景色重着色
    static void setThemedIcon(QAction* action, const QString& resourcePath);
    static void setThemedIcon(QMenu* menu, const QString& resourcePath);
    static void setThemedIcon(QDockWidget* dock, const QString& resourcePath);
    // 按 "themeIconPath" 属性遍历 root 的子对象，重建全部主题化图标
    static void refreshThemedIcons(QWidget* root);

signals:
    void themeChanged(Theme theme);

private:
    void loadStyleSheet(const QString& path);
    void updateWindowIcon();
    void applyWindowChrome();

    QWidget* m_hostWindow = nullptr;
    Theme    m_theme = Dark;
};
