#include "converter/VectorConverter.h"
#include "core/GdalInit.h"
#include "core/PathUtils.h"

#include <QCoreApplication>
#include <QFileInfo>

#include <gdal_priv.h>
#include <ogrsf_frmts.h>

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("VectorConverter", text);
}

// 把源数据集的所有图层复制到目标数据集
bool copyAllLayers(GDALDataset* src, GDALDataset* dst)
{
    const int layerCount = src->GetLayerCount();
    bool ok = (layerCount > 0);

    for (int i = 0; i < layerCount; ++i)
    {
        OGRLayer* srcLayer = src->GetLayer(i);
        if (!srcLayer)
        {
            ok = false;
            continue;
        }
        if (!dst->CopyLayer(srcLayer, srcLayer->GetName(), nullptr))
            ok = false;
    }
    return ok;
}

} // namespace

QList<VectorConverter::FormatInfo> VectorConverter::getExportFormats()
{
    return {
        { tr("ESRI Shapefile"), QStringLiteral("shp"),     QStringLiteral("ESRI Shapefile") },
        { tr("GeoJSON"),        QStringLiteral("geojson"), QStringLiteral("GeoJSON") },
        { tr("KML"),            QStringLiteral("kml"),     QStringLiteral("KML") },
        { tr("GeoPackage"),     QStringLiteral("gpkg"),    QStringLiteral("GPKG") },
        { tr("GML"),            QStringLiteral("gml"),     QStringLiteral("GML") },
        { tr("CSV"),            QStringLiteral("csv"),     QStringLiteral("CSV") },
        { tr("MapInfo TAB"),    QStringLiteral("tab"),     QStringLiteral("MapInfo File") },
        { tr("DXF"),            QStringLiteral("dxf"),     QStringLiteral("DXF") },
    };
}

QStringList VectorConverter::getImportFormatsFilter()
{
    const QStringList exts = { QStringLiteral("*.shp"),  QStringLiteral("*.geojson"),
                               QStringLiteral("*.json"), QStringLiteral("*.kml"),
                               QStringLiteral("*.kmz"),  QStringLiteral("*.gpkg"),
                               QStringLiteral("*.gml"),  QStringLiteral("*.csv"),
                               QStringLiteral("*.tab"),  QStringLiteral("*.mif"),
                               QStringLiteral("*.dxf"),  QStringLiteral("*.dgn") };

    QStringList filters;
    filters << tr("All Supported Vectors (%1)").arg(exts.join(QLatin1Char(' ')));
    filters << tr("ESRI Shapefile (*.shp)");
    filters << tr("GeoJSON (*.geojson *.json)");
    filters << tr("KML (*.kml *.kmz)");
    filters << tr("GeoPackage (*.gpkg)");
    filters << tr("GML (*.gml)");
    filters << tr("CSV (*.csv)");
    filters << tr("All Files (*)");
    return filters;
}

QString VectorConverter::driverFromExt(const QString& ext)
{
    const QString target = ext.toLower();
    for (const FormatInfo& f : getExportFormats())
    {
        if (f.extension == target)
            return f.driver;
    }
    return QString();
}

QString VectorConverter::convertFile(const QString& inputPath,
                                     const QString& outputFormat,
                                     const QString& outputPath)
{
    ensureGdalRegistered();

    const QString driverName = driverFromExt(outputFormat);
    if (driverName.isEmpty())
        return tr("Unsupported vector output format: %1").arg(outputFormat);

    GDALDriver* driver = GetGDALDriverManager()->GetDriverByName(driverName.toUtf8().constData());
    if (!driver)
        return tr("GDAL driver not available: %1").arg(driverName);

    GDALDataset* src = static_cast<GDALDataset*>(
        GDALOpenEx(PathUtils::toUtf8(inputPath).c_str(),
                   GDAL_OF_VECTOR | GDAL_OF_READONLY, nullptr, nullptr, nullptr));
    if (!src)
        return tr("Failed to open vector: %1").arg(QFileInfo(inputPath).fileName());

    PathUtils::ensureParentDirectory(outputPath);

    const QByteArray outPath = outputPath.toUtf8();
    if (QFileInfo::exists(outputPath))
        driver->Delete(outPath.constData());

    GDALDataset* dst = driver->Create(outPath.constData(), 0, 0, 0, GDT_Unknown, nullptr);
    bool ok = false;
    if (dst)
    {
        ok = copyAllLayers(src, dst);
        GDALClose(dst);
    }
    GDALClose(src);

    if (!ok)
        return tr("Failed to write vector: %1").arg(QFileInfo(outputPath).fileName());

    return QString();
}
