#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

class QAction;
class QMenu;

// 最近文件列表：持有条目、重建菜单、立即落盘。
// 菜单标题与“清除”动作由外部创建（它们的文本随语言切换重译），
// 这里只负责填充文件条目并发出请求信号。
class RecentFiles : public QObject
{
    Q_OBJECT

public:
    RecentFiles(QMenu* menu, QAction* clearAction, QObject* parent = nullptr);

    const QStringList& files() const { return m_files; }
    void setFiles(const QStringList& files);

    // 追加到列表首部（去重、按设置裁剪），随后重建菜单并立即落盘
    void add(const QString& filePath);
    void clear();
    // 语言/主题变化后重建菜单条目
    void rebuildMenu();
    // 只写设置，不改变内存中的列表
    void save() const;

signals:
    void changed(const QStringList& files);
    // 用户点击了某个最近文件
    void fileRequested(const QString& filePath);

private:
    QStringList m_files;
    QMenu*      m_menu = nullptr;
    QAction*    m_clearAction = nullptr;
};
