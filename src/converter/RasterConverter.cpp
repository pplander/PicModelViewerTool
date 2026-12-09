#include "converter/RasterConverter.h"
#include "core/GdalInit.h"
#include "core/PathUtils.h"

#include <QCoreApplication>
#include <QFileInfo>

#include <gdal_priv.h>

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("RasterConverter", text);
}

} // namespace

QList<RasterConverter::FormatInfo> RasterConverter::getExportFormats()
{
    return {
        { tr("GeoTIFF"),    QStringLiteral("tif"), QStringLiteral("GTiff") },
        { tr("PNG"),        QStringLiteral("png"), QStringLiteral("PNG") },
        { tr("JPEG"),       QStringLiteral("jpg"), QStringLiteral("JPEG") },
        { tr("JPEG 2000"),  QStringLiteral("jp2"), QStringLiteral("JP2OpenJPEG") },
        { tr("Erdas IMG"),  QStringLiteral("img"), QStringLiteral("HFA") },
        { tr("BMP"),        QStringLiteral("bmp"), QStringLiteral("BMP") },
        { tr("GIF"),        QStringLiteral("gif"), QStringLiteral("GIF") },
        { tr("ENVI"),       QStringLiteral("hdr"), QStringLiteral("ENVI") },
    };
}

QString RasterConverter::driverFromExt(const QString& ext)
{
    const QString target = ext.toLower();
    for (const FormatInfo& f : getExportFormats())
    {
        if (f.extension == target)
            return f.driver;
    }
    return QString();
}

QStringList RasterConverter::getImportFormatsFilter()
{
    const QStringList exts = { QStringLiteral("*.tif"),  QStringLiteral("*.tiff"),
                               QStringLiteral("*.png"),  QStringLiteral("*.jpg"),
                               QStringLiteral("*.jpeg"), QStringLiteral("*.jp2"),
                               QStringLiteral("*.img"),  QStringLiteral("*.bmp"),
                               QStringLiteral("*.gif"),  QStringLiteral("*.hdr"),
                               QStringLiteral("*.vrt"),  QStringLiteral("*.dem"),
                               QStringLiteral("*.asc") };

    QStringList filters;
    filters << tr("All Supported Rasters (%1)").arg(exts.join(QLatin1Char(' ')));
    filters << tr("GeoTIFF (*.tif *.tiff)");
    filters << tr("PNG (*.png)");
    filters << tr("JPEG (*.jpg *.jpeg)");
    filters << tr("JPEG 2000 (*.jp2)");
    filters << tr("Erdas IMG (*.img)");
    filters << tr("All Files (*)");
    return filters;
}

QString RasterConverter::convertFile(const QString& inputPath,
                                     const QString& outputFormat,
                                     const QString& outputPath)
{
    ensureGdalRegistered();

    const QString driverName = driverFromExt(outputFormat);
    if (driverName.isEmpty())
        return tr("Unsupported raster output format: %1").arg(outputFormat);

    GDALDriver* driver = GetGDALDriverManager()->GetDriverByName(driverName.toUtf8().constData());
    if (!driver)
        return tr("GDAL driver not available: %1").arg(driverName);

    GDALDataset* src = static_cast<GDALDataset*>(
        GDALOpenEx(PathUtils::toUtf8(inputPath).c_str(),
                   GDAL_OF_RASTER | GDAL_OF_READONLY, nullptr, nullptr, nullptr));
    if (!src)
        return tr("Failed to open raster: %1").arg(QFileInfo(inputPath).fileName());

    PathUtils::ensureParentDirectory(outputPath);

    GDALDataset* dst = driver->CreateCopy(outputPath.toUtf8().constData(),
                                          src, FALSE, nullptr, nullptr, nullptr);
    const bool ok = (dst != nullptr);

    if (dst)
        GDALClose(dst);
    GDALClose(src);

    if (!ok)
        return tr("Failed to write raster: %1").arg(QFileInfo(outputPath).fileName());

    return QString();
}
