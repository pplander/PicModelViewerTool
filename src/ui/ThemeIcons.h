#pragma once

#include <QColor>
#include <QIcon>
#include <QPixmap>
#include <QString>

// 单色 SVG 图标的主题化渲染。
// 资源里的图标统一用占位色 #B0B8C8 / __THEME_COLOR__ 绘制，这里把它们替换成
// 当前主题的前景色再栅格化为多尺寸 QIcon 并缓存；切换主题时先 setForeground()
// 再让调用方刷新各 QAction / QDockWidget 的图标即可整体换色。
namespace ThemeIcons {

void setForeground(const QColor& color);
QColor foreground();

QIcon icon(const QString& resourcePath);
QIcon icon(const QString& resourcePath, const QColor& color);
QPixmap pixmap(const QString& resourcePath, int size);
QPixmap pixmap(const QString& resourcePath, int size, const QColor& color);

} // namespace ThemeIcons
