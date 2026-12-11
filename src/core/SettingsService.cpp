#include "core/SettingsService.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QMainWindow>
#include <QSettings>
#include <QWidget>

namespace {

// 与历史版本保持一致，避免升级后丢失最近文件
const char* const kOrganization = "PicModelViewer";
const char* const kApplication  = "PicModelViewerTool";

// Dock 布局状态的格式版本。早期版本给 Dock 没设 objectName，saveState 会把
// 所有 Dock 存到同一个空键上，restoreState 时布局项指向已释放控件，启动
// 阶段直接访问违例。旧格式状态一律丢弃，让新版本重新生成一份正确的。
// v3：UI 重构后 Dock 最小宽度与默认宽度变更，旧布局（右侧面板被挤成窄条）一并作废。
// v4：右侧标签页 Dock 默认加宽到 360，让 4 个页签标题完整显示。
const int kWindowStateVersion = 4;

QSettings makeSettings()
{
    return QSettings(QString::fromLatin1(kOrganization), QString::fromLatin1(kApplication));
}

} // namespace

QString SettingsService::key(const char* name)
{
    return QString::fromLatin1(name);
}

void SettingsService::initialize()
{
    QCoreApplication::setOrganizationName(QString::fromLatin1(kOrganization));
    QCoreApplication::setApplicationName(QString::fromLatin1(kApplication));
}

QStringList SettingsService::recentFiles()
{
    return makeSettings().value(key("RecentFiles")).toStringList();
}

void SettingsService::setRecentFiles(const QStringList& files)
{
    QSettings settings = makeSettings();
    settings.setValue(key("RecentFiles"), files);
    settings.sync();
}

int SettingsService::theme()
{
    return makeSettings().value(key("Theme"), 0).toInt();
}

void SettingsService::setTheme(int theme)
{
    QSettings settings = makeSettings();
    settings.setValue(key("Theme"), theme);
    settings.sync();
}

int SettingsService::undoLimit()
{
    const int value = makeSettings().value(key("UndoLimit"), 100).toInt();
    return qBound(5, value, 1000);
}

void SettingsService::setUndoLimit(int steps)
{
    QSettings settings = makeSettings();
    settings.setValue(key("UndoLimit"), qBound(5, steps, 1000));
    settings.sync();
}

int SettingsService::maxRecentFiles()
{
    const int value = makeSettings().value(key("MaxRecentFiles"), 10).toInt();
    return qBound(0, value, 50);
}

void SettingsService::setMaxRecentFiles(int count)
{
    QSettings settings = makeSettings();
    settings.setValue(key("MaxRecentFiles"), qBound(0, count, 50));
    settings.sync();
}

QString SettingsService::logDirectory()
{
    return makeSettings().value(key("LogDirectory")).toString();
}

void SettingsService::setLogDirectory(const QString& dir)
{
    QSettings settings = makeSettings();
    if (dir.isEmpty())
        settings.remove(key("LogDirectory"));
    else
        settings.setValue(key("LogDirectory"), dir);
    settings.sync();
}

bool SettingsService::onDemandRendering()
{
    return makeSettings().value(key("OnDemandRendering"), true).toBool();
}

void SettingsService::setOnDemandRendering(bool enabled)
{
    QSettings settings = makeSettings();
    settings.setValue(key("OnDemandRendering"), enabled);
    settings.sync();
}

QString SettingsService::lastDirectory(const QString& kind)
{
    return makeSettings().value(QStringLiteral("LastDir/") + kind).toString();
}

void SettingsService::setLastDirectory(const QString& kind, const QString& dir)
{
    QSettings settings = makeSettings();
    const QString settingKey = QStringLiteral("LastDir/") + kind;

    if (dir.isEmpty())
        settings.remove(settingKey);   // 空值 = 清除记忆，避免下次弹回到失效目录
    else
        settings.setValue(settingKey, dir);

    settings.sync();
}

void SettingsService::restoreWindow(QWidget* window)
{
    QMainWindow* mainWindow = qobject_cast<QMainWindow*>(window);
    if (!mainWindow)
        return;

    QSettings settings = makeSettings();

    const QByteArray geometry = settings.value(key("Window/Geometry")).toByteArray();
    if (!geometry.isEmpty())
        mainWindow->restoreGeometry(geometry);

    // 只恢复当前格式版本的 Dock 布局
    const int stateVersion = settings.value(key("Window/StateVersion"), 0).toInt();
    if (stateVersion == kWindowStateVersion)
    {
        const QByteArray state = settings.value(key("Window/State")).toByteArray();
        if (!state.isEmpty())
            mainWindow->restoreState(state);
    }
    else if (settings.contains(key("Window/State")))
    {
        // 旧版布局数据不可信，直接清除，避免下次再被误用
        settings.remove(key("Window/State"));
        settings.sync();
    }
}

void SettingsService::saveWindow(QWidget* window)
{
    QMainWindow* mainWindow = qobject_cast<QMainWindow*>(window);
    if (!mainWindow)
        return;

    QSettings settings = makeSettings();
    settings.setValue(key("Window/Geometry"), mainWindow->saveGeometry());
    settings.setValue(key("Window/State"), mainWindow->saveState(kWindowStateVersion));
    settings.setValue(key("Window/StateVersion"), kWindowStateVersion);
    settings.sync();
}

void SettingsService::clear()
{
    QSettings settings = makeSettings();
    settings.clear();
    settings.sync();
}
