#include "ui/RecentFiles.h"

#include "core/SettingsService.h"
#include "ui/ThemeController.h"

#include <QAction>
#include <QCoreApplication>
#include <QFileInfo>
#include <QMenu>

namespace
{
// 复用 MainWindow 上下文里已有的翻译条目：这些文案原本写在 MainWindow 中，
// 换到独立类后不能变成未翻译的新上下文。必须直接写 QCoreApplication::translate(...)：
// lupdate 不识别自定义包装函数，包装转发会让条目在 .ts 里变成 vanished。
} // namespace

RecentFiles::RecentFiles(QMenu* menu, QAction* clearAction, QObject* parent)
    : QObject(parent)
    , m_menu(menu)
    , m_clearAction(clearAction)
{
}

void RecentFiles::setFiles(const QStringList& files)
{
    m_files = files;
}

void RecentFiles::rebuildMenu()
{
    if (!m_menu)
        return;

    m_menu->clear();

    if (m_files.isEmpty())
    {
        QAction* emptyAction = m_menu->addAction(
            QCoreApplication::translate("MainWindow", "No recent files"));
        emptyAction->setEnabled(false);
    }
    else
    {
        for (const QString& file : m_files)
        {
            QAction* action = m_menu->addAction(QFileInfo(file).fileName());
            ThemeController::setThemedIcon(action, QStringLiteral(":/icons/file.svg"));
            action->setToolTip(file);
            action->setData(file);
            connect(action, &QAction::triggered, this, [this, file]() {
                emit fileRequested(file);
            });
        }
        m_menu->addSeparator();
    }

    if (m_clearAction)
        m_menu->addAction(m_clearAction);
}

void RecentFiles::add(const QString& filePath)
{
    const int limit = SettingsService::maxRecentFiles();
    if (limit <= 0)
        return;   // 用户在偏好设置里关闭了最近文件记录

    m_files.removeAll(filePath);
    m_files.prepend(filePath);
    while (m_files.size() > limit)
        m_files.removeLast();

    rebuildMenu();
    emit changed(m_files);

    // 立即落盘：即使随后发生崩溃，也能保留最近文件记录
    save();
    SettingsService::setLastDirectory(QStringLiteral("open"), QFileInfo(filePath).absolutePath());
}

void RecentFiles::clear()
{
    m_files.clear();
    rebuildMenu();
    emit changed(m_files);
    save();
}

void RecentFiles::save() const
{
    SettingsService::setRecentFiles(m_files);
}
