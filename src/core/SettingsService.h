#pragma once

#include <QString>
#include <QStringList>

class QWidget;

// 统一的应用设置入口：组织名/键名只在此定义，避免各处硬编码字符串，
// 并提供窗口几何、Dock 布局、最近目录的持久化。
class SettingsService
{
public:
    static void initialize();

    // ---- 最近文件 ----
    static QStringList recentFiles();
    static void        setRecentFiles(const QStringList& files);

    // ---- 界面偏好 ----
    static int  theme();          // MainWindow::Theme 的整型值
    static void setTheme(int theme);

    // ---- 目录记忆（kind: "model"/"image"/"raster"/"vector"/"convert"）
    // 传入空串等价于清除该 kind 的记忆。
    static QString lastDirectory(const QString& kind);
    static void    setLastDirectory(const QString& kind, const QString& dir);

    // ---- 窗口与 Dock 布局 ----
    static void restoreWindow(QWidget* window);
    static void saveWindow(QWidget* window);

    static void clear();

private:
    static QString key(const char* name);
};
