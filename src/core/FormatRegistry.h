#pragma once

#include <QString>
#include <QStringList>
#include <QVector>

// 文件类别：决定用哪个加载器打开，以及批量转换归属哪个 Tab。
enum class FileCategory
{
    Model = 0,
    Image,
    Raster,
    Vector,
    Unknown
};

// 单个格式的注册信息。
struct FormatEntry
{
    QString      extension;                  // 小写、不含点，例如 "osgb"
    FileCategory category = FileCategory::Unknown;
    QString      loader;                     // "OSG" / "Assimp" / "Qt" / "GDAL"
    bool         canImport = true;
};

// 全应用唯一的格式知识来源：打开对话框过滤器、拖放分发、
// 批量转换输入过滤都从这里取值，避免扩展名列表散落多处。
class FormatRegistry
{
public:
    static const QVector<FormatEntry>& entries();

    // 按与 UI 打开顺序一致的优先级判定：Vector > Raster > Image > Model
    // （同一扩展名可能属于多类，例如 tif 既能被 Qt 当图片也能被 GDAL 当栅格）
    static FileCategory categoryOf(const QString& extensionOrPath);
    static bool         isSupported(const QString& extensionOrPath);

    static bool isModel(const QString& extensionOrPath);
    static bool isImage(const QString& extensionOrPath);
    static bool isRaster(const QString& extensionOrPath);
    static bool isVector(const QString& extensionOrPath);

    // 指定类别中可导入的扩展名（小写、无点、已排序）
    static QStringList importExtensions(FileCategory category);
    // 模型格式按加载器细分（"OSG" / "Assimp"）
    static QStringList importExtensionsByLoader(const QString& loader);
    // 全部扩展名并集（小写、无点、已排序）
    static QStringList allExtensions();

    // 打开对话框："*.ext *.ext2"
    static QStringList globPatterns(FileCategory category);
    // 打开对话框分组过滤器："Models (*.osg *.obj ...)"
    static QString groupFilter(FileCategory category);
    // 打开对话框完整过滤器：
    // "All Supported Files (*.a *.b ...);;3D Models (...);;Images (...);;...;;All Files (*)"
    static QString allSupportedFilter();
    // 导入对话框过滤器：只含可导入的模型与矢量（图片/栅格没有追加语义）
    static QString importableFilter();
    // 批量转换输出格式（图片）
    static QStringList imageExportFormats();
    // 批量转换输出格式（模型）：OSG 写盘能力与 Assimp 导出能力的**编译期候选**。
    // 运行时真实可用的格式由 ModelConverter 按已安装插件与 Assimp 导出器二次筛选。
    static QStringList osgExportFormats();
    static QStringList assimpExportFormats();
    static QStringList modelExportFormats();

    static QString categoryLabel(FileCategory category);

private:
    // 从扩展名或路径中取出规范化扩展名（小写、无点）
    static QString cleanExtension(const QString& extensionOrPath);
};
