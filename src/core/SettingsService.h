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

    // ---- 内存与体验偏好 ----
    // 撤销步数上限：简化/材质等命令保存的是深拷贝快照，不限制会随操作
    // 次数线性涨内存。默认 100，允许 5~1000。
    static int  undoLimit();
    static void setUndoLimit(int steps);
    // 最近文件保留条数，默认 10，允许 0~50（0 = 不记录）。
    static int  maxRecentFiles();
    static void setMaxRecentFiles(int count);
    // 日志目录：空串表示使用系统临时目录下的默认位置
    static QString logDirectory();
    static void    setLogDirectory(const QString& dir);
    // 按需渲染（静态场景停帧）。关闭后恢复常驻满帧，仅用于排查显示问题。
    static bool onDemandRendering();
    static void setOnDemandRendering(bool enabled);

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
