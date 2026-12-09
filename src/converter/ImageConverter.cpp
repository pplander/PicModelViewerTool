#include "converter/ImageConverter.h"
#include "core/FormatRegistry.h"
#include "core/PathUtils.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>

#include <algorithm>

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("ImageConverter", text);
}

// "jpg"/"tif" 是界面习惯写法，Qt 的规范名是 jpeg/tiff
QByteArray canonicalWriterFormat(const QString& extension)
{
    QByteArray fmt = extension.toLower().toLatin1();
    if (fmt == "jpg")
        fmt = "jpeg";
    else if (fmt == "tif")
        fmt = "tiff";
    return fmt;
}

} // namespace

QStringList ImageConverter::getExportFormats()
{
    QStringList runtime;
    for (const QByteArray& f : QImageWriter::supportedImageFormats())
        runtime << QString::fromLatin1(f).toLower();

    QStringList out;
    for (const QString& fmt : FormatRegistry::imageExportFormats())
    {
        const QByteArray canonical = canonicalWriterFormat(fmt);
        if (runtime.contains(QString::fromLatin1(canonical)))
            out << fmt;
    }
    return out;
}

QStringList ImageConverter::getImportFormatsFilter()
{
    QStringList patterns;
    for (const QByteArray& f : QImageReader::supportedImageFormats())
        patterns << QStringLiteral("*.") + QString::fromLatin1(f).toLower();
    patterns.removeDuplicates();
    std::sort(patterns.begin(), patterns.end());

    QStringList filters;
    filters << tr("All Supported Images (%1)").arg(patterns.join(QLatin1Char(' ')));
    filters << tr("PNG (*.png)");
    filters << tr("JPEG (*.jpg *.jpeg)");
    filters << tr("BMP (*.bmp)");
    filters << tr("TIFF (*.tif *.tiff)");
    filters << tr("WebP (*.webp)");
    filters << tr("All Files (*)");
    return filters;
}

QString ImageConverter::convertFile(const QString& inputPath,
                                    const QString& outputFormat,
                                    const QString& outputPath)
{
    QImageReader reader(inputPath);
    reader.setAutoTransform(true);

    const QImage image = reader.read();
    if (image.isNull())
        return tr("Failed to read image: %1 (%2)")
            .arg(QFileInfo(inputPath).fileName(), reader.errorString());

    if (!PathUtils::ensureParentDirectory(outputPath))
        return tr("Cannot create output directory for: %1").arg(outputPath);

    QImageWriter writer(outputPath, canonicalWriterFormat(outputFormat));
    if (!writer.write(image))
        return tr("Failed to write image: %1 (%2)")
            .arg(QFileInfo(outputPath).fileName(), writer.errorString());

    return QString();
}
