#include "converter/ModelConverter.h"
#include "loader/ModelLoader.h"
#include "core/FormatRegistry.h"
#include "core/PathUtils.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>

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

} // namespace

QStringList ModelConverter::getOSGExportFormats()
{
    return FormatRegistry::osgExportFormats();
}

QStringList ModelConverter::getAssimpExportFormats()
{
    return FormatRegistry::assimpExportFormats();
}

QStringList ModelConverter::getAllExportFormats()
{
    return FormatRegistry::modelExportFormats();
}

QStringList ModelConverter::getExportFormatsFilter()
{
    QStringList allExts;
    for (const QString& fmt : getAllExportFormats())
        allExts << QStringLiteral("*.%1").arg(fmt);

    QStringList filters;
    filters << tr("All Supported Formats (%1)").arg(allExts.join(QLatin1Char(' ')));
    filters << tr("OSG Native (*.osg *.osgb *.ive)");
    filters << tr("Wavefront OBJ (*.obj)");
    filters << tr("3D Studio (*.3ds)");
    filters << tr("STL (*.stl)");
    filters << tr("Stanford PLY (*.ply)");
    filters << tr("AutoCAD DXF (*.dxf)");
    filters << tr("Autodesk FBX (*.fbx)");
    filters << tr("glTF (*.gltf *.glb)");
    filters << tr("COLLADA (*.dae)");
    filters << tr("STEP (*.stp)");
    filters << tr("All Files (*)");
    return filters;
}

bool ModelConverter::isOSGExportFormat(const QString& format)
{
    return getOSGExportFormats().contains(format.toLower());
}

bool ModelConverter::isAssimpExportFormat(const QString& format)
{
    return getAssimpExportFormats().contains(format.toLower());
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
