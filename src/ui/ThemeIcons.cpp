#include "ui/ThemeIcons.h"

#include <QFile>
#include <QHash>
#include <QPainter>
#include <QPixmap>
#include <QSvgRenderer>

namespace {

QColor  g_foreground(0xcd, 0xd5, 0xe3);
QHash<QString, QIcon> g_iconCache;

// 资源里的占位色：图标源文件统一用 #B0B8C8 描边，个别模板用 __THEME_COLOR__
QString loadTintedSvg(const QString& resourcePath, const QColor& color)
{
    QFile file(resourcePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();

    QString svg = QString::fromUtf8(file.readAll());
    svg.replace(QStringLiteral("#B0B8C8"), color.name(), Qt::CaseInsensitive);
    svg.replace(QStringLiteral("__THEME_COLOR__"), color.name());
    return svg;
}

} // namespace

namespace ThemeIcons {

void setForeground(const QColor& color)
{
    if (!color.isValid() || color == g_foreground)
        return;

    g_foreground = color;
    g_iconCache.clear();   // 前景色变了，缓存全部失效
}

QColor foreground()
{
    return g_foreground;
}

QIcon icon(const QString& resourcePath)
{
    return icon(resourcePath, g_foreground);
}

QIcon icon(const QString& resourcePath, const QColor& color)
{
    const QColor tint = color.isValid() ? color : g_foreground;
    const QString key = resourcePath + QLatin1Char('|') + tint.name();
    auto it = g_iconCache.constFind(key);
    if (it != g_iconCache.constEnd())
        return it.value();

    const QString svg = loadTintedSvg(resourcePath, tint);
    QSvgRenderer renderer(svg.toUtf8());
    if (!renderer.isValid())
        return QIcon();

    QIcon icon;
    static const int kSizes[] = { 16, 20, 22, 24, 28, 32, 40, 48, 64, 96, 128 };
    for (int size : kSizes)
    {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);
        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);
        renderer.render(&painter, QRectF(0, 0, size, size));
        painter.end();
        icon.addPixmap(pixmap);
    }

    g_iconCache.insert(key, icon);
    return icon;
}

QPixmap pixmap(const QString& resourcePath, int size)
{
    return pixmap(resourcePath, size, g_foreground);
}

QPixmap pixmap(const QString& resourcePath, int size, const QColor& color)
{
    const QString svg = loadTintedSvg(resourcePath, color.isValid() ? color : g_foreground);
    QSvgRenderer renderer(svg.toUtf8());
    if (!renderer.isValid())
        return QPixmap();

    QPixmap pixmap(size, size);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.setRenderHint(QPainter::Antialiasing, true);
    renderer.render(&painter, QRectF(0, 0, size, size));
    painter.end();
    return pixmap;
}

} // namespace ThemeIcons
