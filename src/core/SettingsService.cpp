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

    const QByteArray state = settings.value(key("Window/State")).toByteArray();
    if (!state.isEmpty())
        mainWindow->restoreState(state);
}

void SettingsService::saveWindow(QWidget* window)
{
    QMainWindow* mainWindow = qobject_cast<QMainWindow*>(window);
    if (!mainWindow)
        return;

    QSettings settings = makeSettings();
    settings.setValue(key("Window/Geometry"), mainWindow->saveGeometry());
    settings.setValue(key("Window/State"), mainWindow->saveState());
    settings.sync();
}

void SettingsService::clear()
{
    QSettings settings = makeSettings();
    settings.clear();
    settings.sync();
}
