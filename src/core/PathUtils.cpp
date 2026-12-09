#include "core/PathUtils.h"

#include <QDir>
#include <QFileInfo>

namespace PathUtils
{

QString outputPathFor(const QString& inputPath, const QString& outputDir, const QString& outputExt)
{
    const QFileInfo info(inputPath);
    const QString ext = outputExt.startsWith(QLatin1Char('.'))
                            ? outputExt.mid(1).toLower()
                            : outputExt.toLower();
    return QDir(outputDir).filePath(info.completeBaseName() + QLatin1Char('.') + ext);
}

bool ensureParentDirectory(const QString& filePath)
{
    const QFileInfo info(filePath);
    QDir dir = info.absoluteDir();
    return dir.exists() || dir.mkpath(QStringLiteral("."));
}

bool containsNonAscii(const QString& text)
{
    for (const QChar ch : text)
    {
        if (ch.unicode() > 127)
            return true;
    }
    return false;
}

std::string toLocal8Bit(const QString& text)
{
    return text.toLocal8Bit().toStdString();
}

std::string toUtf8(const QString& text)
{
    return text.toUtf8().toStdString();
}

} // namespace PathUtils
