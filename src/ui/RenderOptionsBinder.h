#pragma once

#include <QObject>

class QAction;
class QMenu;
class OSGWidget;

// 渲染开关（光照 / 贴图 / 双面 / 离屏帧缓冲）的菜单绑定。
// 菜单项与 3D 视图里的键盘 l/t/b/e 共用同一份状态：
// 勾选变化写入 OSGWidget，OSGWidget 的状态变化再回写勾选。
class RenderOptionsBinder : public QObject
{
    Q_OBJECT

public:
    RenderOptionsBinder(OSGWidget* view, QMenu* menu, QObject* parent = nullptr);

    QMenu*   menu() const { return m_menu; }
    QAction* lightingAction() const { return m_lighting; }
    QAction* texturesAction() const { return m_textures; }
    QAction* backfaceAction() const { return m_backface; }
    QAction* offscreenFramebufferAction() const { return m_offscreen; }

    // 语言切换后重设菜单与各项文本
    void retranslate();

private:
    QAction* createToggle(const QString& objectName, const QString& text,
                          const QString& iconPath, const QString& statusTip);

    OSGWidget* m_view = nullptr;
    QMenu*     m_menu = nullptr;
    QAction*   m_lighting = nullptr;
    QAction*   m_textures = nullptr;
    QAction*   m_backface = nullptr;
    QAction*   m_offscreen = nullptr;
};
