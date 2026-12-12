#include "converter/ModelConverter.h"
#include "loader/ModelLoader.h"
#include "core/FormatRegistry.h"
#include "core/PathUtils.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

#include <osgDB/Registry>
#include <osgDB/WriteFile>

#include <assimp/Exporter.hpp>
#include <assimp/Importer.hpp>
#include <assimp/scene.h>
#include <assimp/postprocess.h>

namespace {

QString tr(const char* text)
{
    return QCoreApplication::translate("ModelConverter", text);
}

// "Wavefront OBJ (*.obj)" 形式的过滤项
QString filterFor(const QString& label, const QStringList& extensions)
{
    QStringList globs;
    globs.reserve(extensions.size());
    for (const QString& ext : extensions)
        globs << QStringLiteral("*.%1").arg(ext);
    return QStringLiteral("%1 (%2)").arg(label, globs.join(QLatin1Char(' ')));
}

} // namespace

QStringList ModelConverter::getOSGExportFormats()
{
    // FormatRegistry 给的是编译期候选；这里用 osgDB 注册表筛掉未安装插件的
    // 格式（getReaderWriterForExtension 会按需加载插件，加载失败返回 nullptr）。
    QStringList        out;
    osgDB::Registry*   registry = osgDB::Registry::instance();
    for (const QString& fmt : FormatRegistry::osgExportFormats())
    {
        const std::string ext = fmt.toLocal8Bit().constData();
        if (registry->getReaderWriterForExtension(ext) != nullptr)
            out << fmt;
    }
    return out;
}

QStringList ModelConverter::getAssimpExportFormats()
{
    // 以 Assimp 运行时格式表为准：同一扩展名可能有多个导出器（如 gltf/gltf2），
    // 只保留扩展名并去重。
    QStringList out;
    Assimp::Exporter exporter;
    for (size_t i = 0; i < exporter.GetExportFormatCount(); ++i)
    {
        const aiExportFormatDesc* desc = exporter.GetExportFormatDescription(i);
        if (!desc || !desc->fileExtension)
            continue;

        const QString ext = QString::fromLatin1(desc->fileExtension).toLower();
        if (!ext.isEmpty() && !out.contains(ext))
            out << ext;
    }
    out.sort();
    return out;
}

QStringList ModelConverter::getAllExportFormats()
{
    QStringList out = getOSGExportFormats();
    for (const QString& fmt : getAssimpExportFormats())
    {
        if (!out.contains(fmt))
            out << fmt;
    }
    return out;
}

QString ModelConverter::sceneExportFilter()
{
    const QStringList osg    = getOSGExportFormats();
    const QStringList assimp = getAssimpExportFormats();

    // 分两组而不是一个超长的 All Supported：Windows 下过滤字符串过长时
    // QFileDialog 会静默退化成不过滤。
    QStringList filters;
    if (!osg.isEmpty())
        filters << filterFor(tr("OSG Native / CAD"), osg);
    if (!assimp.isEmpty())
        filters << filterFor(tr("Assimp Export"), assimp);
    filters << tr("All Files (*)");
    return filters.join(QStringLiteral(";;"));
}

QStringList ModelConverter::getExportFormatsFilter()
{
    // 与场景导出共用同一套分组；批量转换面板自行拼下拉，不使用本函数
    return sceneExportFilter().split(QStringLiteral(";;"), Qt::SkipEmptyParts);
}

bool ModelConverter::isOSGExportFormat(const QString& format)
{
    return getOSGExportFormats().contains(format.toLower());
}

bool ModelConverter::isAssimpExportFormat(const QString& format)
{
    return getAssimpExportFormats().contains(format.toLower());
}

QString ModelConverter::exportNode(osg::Node* node, const QString& outputPath)
{
    if (!node)
        return tr("Nothing to export");

    const QString fmt = QFileInfo(outputPath).suffix().toLower();
    if (fmt.isEmpty())
        return tr("Missing output extension: %1").arg(outputPath);

    // obj/3ds/stl/ply 两边都支持，优先走 OSG：场景就在内存里，不必先落临时文件。
    if (isOSGExportFormat(fmt))
    {
        if (exportWithOSG(node, outputPath))
            return QString();
        return tr("Failed to export: %1").arg(outputPath);
    }

    if (isAssimpExportFormat(fmt))
    {
        if (exportNodeWithAssimp(node, outputPath, fmt))
            return QString();
        return tr("Failed to export via Assimp: %1").arg(outputPath);
    }

    return tr("Unsupported export format: %1").arg(fmt);
}

QString ModelConverter::convertFile(const QString& inputPath,
                                    const QString& outputFormat,
                                    const QString& outputPath)
{
    const QFileInfo inputInfo(inputPath);
    if (!inputInfo.exists())
        return tr("Input file does not exist: %1").arg(inputPath);

    const QString fmt = outputFormat.toLower();

    if (isOSGExportFormat(fmt))
    {
        ModelLoader loader;
        osg::ref_ptr<osg::Node> node = loader.loadFile(inputPath);
        if (!node.valid())
            return tr("Failed to load model: %1").arg(inputPath);

        if (!exportWithOSG(node.get(), outputPath))
            return tr("Failed to export: %1").arg(outputPath);

        return QString();
    }

    if (isAssimpExportFormat(fmt))
    {
        if (!exportWithAssimp(inputPath, outputPath, fmt))
            return tr("Failed to export: %1").arg(outputPath);

        return QString();
    }

    return tr("Unsupported export format: %1").arg(fmt);
}

bool ModelConverter::exportWithOSG(osg::Node* node, const QString& outputPath)
{
    if (!node)
        return false;

    PathUtils::ensureParentDirectory(outputPath);

    const QFileInfo info(outputPath);
    const QString   finalPath = QDir::toNativeSeparators(info.absoluteFilePath());

    // osgDB 在 Windows 上走本地编码，先直写；失败且路径含非 ASCII 时
    // 通过 ASCII 临时文件中转再拷贝，避免中文路径写盘失败。
    if (osgDB::writeNodeFile(*node, PathUtils::toLocal8Bit(outputPath)))
        return true;

    if (!PathUtils::containsNonAscii(outputPath))
        return false;

    QTemporaryDir tempDir;
    if (!tempDir.isValid())
        return false;

    const QString tempPath = tempDir.path() + QStringLiteral("/output_temp.") + info.suffix();
    if (!osgDB::writeNodeFile(*node, PathUtils::toLocal8Bit(tempPath)))
        return false;

    QFile tempFile(tempPath);
    return tempFile.copy(finalPath);
}

bool ModelConverter::exportNodeWithAssimp(osg::Node* node,
                                          const QString& outputPath,
                                          const QString& format)
{
    // Assimp 只能从文件导出：先把内存场景写成 .obj 中继。不选 .osgb 是因为
    // Assimp 读不了 OSG 私有格式；不选 .dae 是因为 OSG 没有 COLLADA 写出插件。
    // 代价：中继只带几何与材质名，纹理文件不会随导出走。
    QTemporaryDir tempDir;
    if (!tempDir.isValid())
        return false;

    const QString relayPath = tempDir.path() + QStringLiteral("/scene_relay.obj");
    if (!exportWithOSG(node, relayPath))
        return false;

    return exportWithAssimp(relayPath, outputPath, format);
}

bool ModelConverter::exportWithAssimp(const QString& inputPath,
                                      const QString& outputPath,
                                      const QString& format)
{
    QTemporaryDir tempDir;
    const bool    tempUsable = tempDir.isValid();

    // Assimp 走 UTF-8，但部分插件仍依赖 ASCII 路径，含中文时统一中转
    QString effectiveInputPath = inputPath;
    if (tempUsable && PathUtils::containsNonAscii(inputPath))
    {
        const QString tempInput = tempDir.path() + QStringLiteral("/input_temp.") +
                                  QFileInfo(inputPath).suffix();
        if (QFile::copy(inputPath, tempInput))
            effectiveInputPath = tempInput;
    }

    Assimp::Importer importer;
    const aiScene* scene = importer.ReadFile(PathUtils::toUtf8(effectiveInputPath),
                                             aiProcess_Triangulate |
                                             aiProcess_JoinIdenticalVertices |
                                             aiProcess_SortByPType);
    if (!scene)
        return false;

    Assimp::Exporter exporter;
    const QString    formatExt = format.toLower();

    std::string exportFormatId;
    for (size_t i = 0; i < exporter.GetExportFormatCount(); ++i)
    {
        const aiExportFormatDesc* desc = exporter.GetExportFormatDescription(i);
        if (desc && QString::fromLatin1(desc->fileExtension).toLower() == formatExt)
        {
            exportFormatId = desc->id;
            break;
        }
    }
    if (exportFormatId.empty())
        return false;

    PathUtils::ensureParentDirectory(outputPath);

    const QFileInfo info(outputPath);
    const bool      needsTempOutput = tempUsable && PathUtils::containsNonAscii(outputPath);
    const QString   effectiveOutputPath =
        needsTempOutput ? tempDir.path() + QStringLiteral("/output_temp.") + info.suffix()
                        : outputPath;

    const aiReturn ret = exporter.Export(scene, exportFormatId, PathUtils::toUtf8(effectiveOutputPath));
    if (ret != AI_SUCCESS)
        return false;

    if (!needsTempOutput)
        return true;

    QFile tempFile(effectiveOutputPath);
    return tempFile.copy(QDir::toNativeSeparators(info.absoluteFilePath()));
}
