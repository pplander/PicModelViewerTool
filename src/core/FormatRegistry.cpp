#include "core/FormatRegistry.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QSet>

#include <algorithm>

namespace {

// ---- 格式表 ---------------------------------------------------------------
// 单一事实来源：新增格式只需在此追加一行，UI 过滤器与加载分发自动生效。
// loader 取值："OSG"（osgDB）、"Assimp"、"Qt"（QImageReader）、"GDAL"

struct RawEntry
{
    const char*  exts;        // 空格分隔的扩展名（小写、无点）
    FileCategory category;
    const char*  loader;
};

const RawEntry kRawTable[] = {
    // ---- 3D 模型 / OSG 原生可读 ----
    { "osg osgb osgt osgx ive obj 3ds dae stl ply lws lwo x dxf ac sha p3d txp bdb rot",
      FileCategory::Model, "OSG" },
    // ---- 3D 模型 / 需经 Assimp 转换 ----
    { "fbx gltf glb amf 3mf bvh csm hmp md2 md3 md5mesh md5anim md5camera mdc mdl ms3d "
      "nff off smd ter xgl zgl m3d m3da a3d a3da assbin assxml assjson pmx q3d q3s raw "
      "sib stp stla stlb ase b3d blend ifc irr irrmesh x3d",
      FileCategory::Model, "Assimp" },
    // ---- 二维图片 / Qt 解码 ----
    { "jpg jpeg png bmp gif tga webp pgm ppm pbm pnm ico xpm xbm",
      FileCategory::Image, "Qt" },
    // ---- GIS 栅格 / GDAL ----
    { "tif tiff img vrt nc hdf h4 h5 adf asc dem dt0 dt1 dt2 grd bil bsq bip "
      "ecw jp2 sid ers pix rst sdat aig ntf nitf",
      FileCategory::Raster, "GDAL" },
    // ---- GIS 矢量 / GDAL ----
    { "shp geojson json kml kmz gpx gml gpkg sqlite db tab mif mid csv",
      FileCategory::Vector, "GDAL" },
};

QVector<FormatEntry> buildEntries()
{
    QVector<FormatEntry> out;
    for (const RawEntry& raw : kRawTable)
    {
        const QStringList exts = QString::fromLatin1(raw.exts)
                                     .split(QLatin1Char(' '), Qt::SkipEmptyParts);
        for (const QString& ext : exts)
        {
            FormatEntry entry;
            entry.extension = ext.toLower();
            entry.category  = raw.category;
            entry.loader    = QString::fromLatin1(raw.loader);
            out.append(entry);
        }
    }
    return out;
}

const QVector<FormatEntry>& entryTable()
{
    static const QVector<FormatEntry> table = buildEntries();
    return table;
}

// 与打开对话框一致的类别优先级：矢量 > 栅格 > 图片 > 模型
FileCategory resolveCategory(const QString& ext)
{
    if (ext.isEmpty())
        return FileCategory::Unknown;

    bool seenModel = false, seenImage = false, seenRaster = false, seenVector = false;
    for (const FormatEntry& e : entryTable())
    {
        if (e.extension != ext)
            continue;
        switch (e.category)
        {
        case FileCategory::Vector: seenVector = true; break;
        case FileCategory::Raster: seenRaster = true; break;
        case FileCategory::Image:  seenImage  = true; break;
        case FileCategory::Model:  seenModel  = true; break;
        default: break;
        }
    }

    if (seenVector) return FileCategory::Vector;
    if (seenRaster) return FileCategory::Raster;
    if (seenImage)  return FileCategory::Image;
    if (seenModel)  return FileCategory::Model;
    return FileCategory::Unknown;
}

} // namespace

// ---------------------------------------------------------------------------

QString FormatRegistry::cleanExtension(const QString& extensionOrPath)
{
    QString ext = extensionOrPath.trimmed();
    if (ext.isEmpty())
        return QString();

    // 输入既可能是 "osgb"，也可能是 "a/b/model.OSGB"
    if (ext.contains(QLatin1Char('/')) || ext.contains(QLatin1Char('\\')) ||
        ext.contains(QLatin1Char('.')))
    {
        ext = QFileInfo(ext).suffix();
    }
    return ext.toLower();
}

const QVector<FormatEntry>& FormatRegistry::entries()
{
    return entryTable();
}

FileCategory FormatRegistry::categoryOf(const QString& extensionOrPath)
{
    return resolveCategory(cleanExtension(extensionOrPath));
}

bool FormatRegistry::isSupported(const QString& extensionOrPath)
{
    return categoryOf(extensionOrPath) != FileCategory::Unknown;
}

bool FormatRegistry::isModel(const QString& extensionOrPath)
{
    return categoryOf(extensionOrPath) == FileCategory::Model;
}

bool FormatRegistry::isImage(const QString& extensionOrPath)
{
    return categoryOf(extensionOrPath) == FileCategory::Image;
}

bool FormatRegistry::isRaster(const QString& extensionOrPath)
{
    return categoryOf(extensionOrPath) == FileCategory::Raster;
}

bool FormatRegistry::isVector(const QString& extensionOrPath)
{
    return categoryOf(extensionOrPath) == FileCategory::Vector;
}

QStringList FormatRegistry::importExtensions(FileCategory category)
{
    QStringList out;
    for (const FormatEntry& e : entryTable())
    {
        if (e.category == category && e.canImport && !out.contains(e.extension))
            out << e.extension;
    }
    out.sort();
    return out;
}

QStringList FormatRegistry::importExtensionsByLoader(const QString& loader)
{
    QStringList out;
    for (const FormatEntry& e : entryTable())
    {
        if (e.category == FileCategory::Model && e.loader == loader &&
            e.canImport && !out.contains(e.extension))
        {
            out << e.extension;
        }
    }
    out.sort();
    return out;
}

QStringList FormatRegistry::allExtensions()
{
    QSet<QString> set;
    for (const FormatEntry& e : entryTable())
        set.insert(e.extension);

    QStringList out(set.begin(), set.end());
    out.sort();
    return out;
}

QStringList FormatRegistry::globPatterns(FileCategory category)
{
    QStringList out;
    for (const QString& ext : importExtensions(category))
        out << QStringLiteral("*.") + ext;
    return out;
}

QString FormatRegistry::categoryLabel(FileCategory category)
{
    switch (category)
    {
    case FileCategory::Model:  return QCoreApplication::translate("FormatRegistry", "3D Models");
    case FileCategory::Image:  return QCoreApplication::translate("FormatRegistry", "Images");
    case FileCategory::Raster: return QCoreApplication::translate("FormatRegistry", "Raster");
    case FileCategory::Vector: return QCoreApplication::translate("FormatRegistry", "Vector");
    default:                   return QCoreApplication::translate("FormatRegistry", "Files");
    }
}

QString FormatRegistry::groupFilter(FileCategory category)
{
    const QStringList patterns = globPatterns(category);
    if (patterns.isEmpty())
        return QString();
    return QStringLiteral("%1 (%2)").arg(categoryLabel(category), patterns.join(QLatin1Char(' ')));
}

QString FormatRegistry::allSupportedFilter()
{
    const QStringList patterns = allExtensions();
    QStringList globs;
    globs.reserve(patterns.size());
    for (const QString& ext : patterns)
        globs << QStringLiteral("*.") + ext;

    QStringList filters;
    filters << QCoreApplication::translate("FormatRegistry", "All Supported Files (%1)")
                   .arg(globs.join(QLatin1Char(' ')));

    // 分组过滤器：与历史对话框一致，用户可以只筛选某一类文件
    const FileCategory order[] = { FileCategory::Model, FileCategory::Image,
                                   FileCategory::Raster, FileCategory::Vector };
    for (FileCategory category : order)
    {
        const QString group = groupFilter(category);
        if (!group.isEmpty())
            filters << group;
    }

    filters << QCoreApplication::translate("FormatRegistry", "All Files (*)");
    return filters.join(QStringLiteral(";;"));
}

QString FormatRegistry::importableFilter()
{
    // 导入 = 追加到现有视图，只有模型与矢量有这种语义；图片/栅格只能打开
    const FileCategory order[] = { FileCategory::Model, FileCategory::Vector };

    QStringList globs;
    QStringList filters;
    for (FileCategory category : order)
    {
        const QStringList patterns = globPatterns(category);
        globs << patterns;
        const QString group = groupFilter(category);
        if (!group.isEmpty())
            filters << group;
    }

    QStringList out;
    out << QCoreApplication::translate("FormatRegistry", "Importable Files (%1)")
               .arg(globs.join(QLatin1Char(' ')));
    out << filters;
    out << QCoreApplication::translate("FormatRegistry", "All Files (*)");
    return out.join(QStringLiteral(";;"));
}

QStringList FormatRegistry::imageExportFormats()
{
    // QImageWriter 能力在此显式收敛，运行时再按实际插件二次筛选
    return { QStringLiteral("png"),  QStringLiteral("jpg"),  QStringLiteral("jpeg"),
             QStringLiteral("bmp"),  QStringLiteral("tiff"), QStringLiteral("tif"),
             QStringLiteral("webp"), QStringLiteral("ppm"),  QStringLiteral("xbm"),
             QStringLiteral("xpm"),  QStringLiteral("ico") };
}

QStringList FormatRegistry::osgExportFormats()
{
    // OSG 写盘插件能处理的模型扩展名全集：osg 插件内部同时注册了
    // osg/osgt/osgb/osgx，osgjs、ive、obj、3ds、stl、dxf 各自独立插件。
    // 注意 ply 插件是只读的（写出报 "file not handled"），ply 只能走 Assimp。
    // 这里只给编译期候选，运行时再按实际安装的插件二次筛选（见 ModelConverter）。
    return { QStringLiteral("osg"),  QStringLiteral("osgt"), QStringLiteral("osgb"),
             QStringLiteral("osgx"), QStringLiteral("osgjs"), QStringLiteral("ive"),
             QStringLiteral("obj"),  QStringLiteral("3ds"),  QStringLiteral("stl"),
             QStringLiteral("dxf") };
}

QStringList FormatRegistry::assimpExportFormats()
{
    return { QStringLiteral("assbin"), QStringLiteral("assxml"), QStringLiteral("assjson"),
             QStringLiteral("obj"),    QStringLiteral("stl"),    QStringLiteral("ply"),
             QStringLiteral("3ds"),    QStringLiteral("dae"),    QStringLiteral("fbx"),
             QStringLiteral("gltf"),   QStringLiteral("glb"),    QStringLiteral("stp"),
             QStringLiteral("x"),      QStringLiteral("ifc"),    QStringLiteral("x3d"),
             QStringLiteral("3mf") };
}

QStringList FormatRegistry::modelExportFormats()
{
    QStringList out = osgExportFormats();
    for (const QString& fmt : assimpExportFormats())
    {
        if (!out.contains(fmt))
            out << fmt;
    }
    return out;
}
