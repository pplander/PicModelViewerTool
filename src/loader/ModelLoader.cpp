#include "loader/ModelLoader.h"
#include "loader/AssimpToOSGConverter.h"
#include "core/FormatRegistry.h"
#include "core/Logger.h"
#include "core/PathUtils.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>
#include <QTemporaryDir>

#include <osg/ComputeBoundsVisitor>
#include <osg/Geode>
#include <osg/Geometry>
#include <osg/Material>
#include <osg/StateAttribute>
#include <osg/Texture2D>
#include <osgDB/FileUtils>
#include <osgDB/ReadFile>

#include <assimp/Importer.hpp>
#include <assimp/postprocess.h>
#include <assimp/scene.h>

namespace {

// 加载期间把文件复制到纯 ASCII 临时目录，规避第三方位库对非 ASCII 路径的
// 支持缺陷。返回空字符串表示无需（或无法）复制。
struct AsciiTempCopy
{
    QTemporaryDir dir;
    QString       path;

    bool isValid() const { return !path.isEmpty(); }
};

void makeAsciiCopy(const QString& filePath, AsciiTempCopy& out)
{
    if (!PathUtils::containsNonAscii(filePath))
        return;
    if (!out.dir.isValid())
        return;

    const QString suffix = QFileInfo(filePath).suffix();
    const QString tempPath = QDir(out.dir.path()).filePath(
        suffix.isEmpty() ? QStringLiteral("input_temp")
                         : QStringLiteral("input_temp.") + suffix);
    if (QFile::copy(filePath, tempPath))
        out.path = tempPath;
}

// Assimp 实际能读哪些扩展名由它自己的导入器注册表决定，
// 这里取回一次并缓存（形如 "*.3ds;*.dae;..."）。
// 用于 OSG 插件缺失时的兜底：例如本机 OSG 没有 DAE 插件，只能交给 Assimp。
bool assimpHandles(const QString& ext)
{
    static const QSet<QString> kSupported = [] {
        Assimp::Importer importer;   // 仅用于取列表，取完即销毁
        aiString list;
        importer.GetExtensionList(list);

        QSet<QString> set;
        const QStringList tokens = QString::fromLatin1(list.C_Str())
                                       .split(QLatin1Char(';'), Qt::SkipEmptyParts);
        for (const QString& token : tokens)
        {
            QString value = token.trimmed().toLower();
            if (value.startsWith(QLatin1Char('*')))
                value = value.mid(1);
            if (value.startsWith(QLatin1Char('.')))
                value = value.mid(1);
            set.insert(value);
        }
        return set;
    }();

    return kSupported.contains(ext);
}

// 加载失败时，用 OSG 通知里出现的致命标记判断是否是“格式损坏/不兼容”
void logLoadFailure(const char* loaderName, const QString& filePath)
{
    Logger::warn(QStringLiteral("%1 failed to load: %2")
                     .arg(QString::fromLatin1(loaderName), filePath));
}

} // namespace

ModelLoader::ModelLoader(QObject* parent)
    : QObject(parent)
{
}

ModelLoadResult ModelLoader::loadResult(const QString& filePath)
{
    ModelLoadResult result;
    result.filePath = filePath;

    const QFileInfo fileInfo(filePath);
    if (!fileInfo.exists() || !fileInfo.isFile())
    {
        result.error = tr("File does not exist: %1").arg(filePath);
        emit loadFinished(false, result.error);
        return result;
    }

    const QString ext = fileInfo.suffix().toLower();

    Logger::clearFatalOsgIssue();

    osg::Node* node       = nullptr;
    QString    loaderUsed;

    // 1) OSG 优先（原生格式最忠实）
    if (ModelLoader::isOSGFormat(ext))
    {
        node = loadWithOSG(filePath);
        if (node)
            loaderUsed = QStringLiteral("OSG");
    }

    // 2) OSG 失败或非原生格式时回退 Assimp；
    //    即使该扩展名在格式表里标为 OSG（如 dae），只要 Assimp 认识就再试一次，
    //    以覆盖“OSG 缺插件”的部署情形。
    if (!node && (ModelLoader::isAssimpFormat(ext) || assimpHandles(ext)))
    {
        node = loadWithAssimp(filePath);
        if (node)
            loaderUsed = QStringLiteral("Assimp");
    }

    // 3) 最后再给 OSG 一次机会（类型表之外的扩展名）
    if (!node)
    {
        node = loadWithOSG(filePath);
        if (node)
            loaderUsed = QStringLiteral("OSG");
    }

    if (!node)
    {
        logLoadFailure("model", filePath);
        result.error = tr("Failed to load model: %1").arg(fileInfo.fileName());
        emit loadFinished(false, result.error);
        return result;
    }

    // OSG 报告过致命问题（如旧版 osgAnimation）说明场景结构残缺，
    // 继续渲染会崩溃，这里直接拒绝并释放节点。
    if (Logger::fatalOsgIssueDetected())
    {
        logLoadFailure("model (fatal OSG warning)", filePath);
        node->unref();   // 引用计数为 1，等价于释放
        result.error = tr("Unsupported or corrupted file: %1").arg(fileInfo.fileName());
        emit loadFinished(false, result.error);
        return result;
    }

    result.node = node;
    calculateModelInfo(node, filePath, loaderUsed);
    result.info = m_modelInfo;

    emit loadFinished(true, tr("Model loaded successfully: %1").arg(fileInfo.fileName()));
    return result;
}

osg::Node* ModelLoader::loadFile(const QString& filePath)
{
    const ModelLoadResult result = loadResult(filePath);
    if (!result.node.valid())
        return nullptr;

    // 兼容旧接口：把结果里的引用转交调用方（值语义 -> 裸指针所有权）
    ModelLoadResult& mutableResult = const_cast<ModelLoadResult&>(result);
    return mutableResult.node.release();
}

osg::Node* ModelLoader::loadWithOSG(const QString& filePath)
{
    std::string stdPath = PathUtils::toLocal8Bit(filePath);
    osg::ref_ptr<osg::Node> node = osgDB::readNodeFile(stdPath);
    if (node.valid())
        return node.release();

    // 非 ASCII 路径回退：复制到临时 ASCII 目录再读
    AsciiTempCopy temp;
    makeAsciiCopy(filePath, temp);
    if (temp.isValid())
    {
        node = osgDB::readNodeFile(PathUtils::toLocal8Bit(temp.path));
        if (node.valid())
            return node.release();
    }

    return nullptr;
}

osg::Node* ModelLoader::loadWithAssimp(const QString& filePath)
{
    const QString basePath = filePath;

    Assimp::Importer importer;
    const unsigned int flags = aiProcess_Triangulate |
                               aiProcess_JoinIdenticalVertices |
                               aiProcess_GenSmoothNormals |
                               aiProcess_CalcTangentSpace |
                               aiProcess_FlipUVs |
                               aiProcess_OptimizeMeshes |
                               aiProcess_OptimizeGraph;

    const aiScene* scene = importer.ReadFile(PathUtils::toUtf8(filePath), flags);

    AsciiTempCopy temp;
    if (!scene || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) || !scene->mRootNode)
    {
        makeAsciiCopy(filePath, temp);
        if (temp.isValid())
            scene = importer.ReadFile(PathUtils::toUtf8(temp.path), flags);
    }

    if (!scene || (scene->mFlags & AI_SCENE_FLAGS_INCOMPLETE) || !scene->mRootNode)
    {
        // Assimp 的失败原因只存在于 importer 内部，不记录就无法定位格式问题
        Logger::warn(QStringLiteral("assimp import failed: %1 (%2)")
                         .arg(filePath, QString::fromUtf8(importer.GetErrorString())));
        return nullptr;
    }

    AssimpToOSGConverter converter;
    // 贴图相对路径按原始文件所在目录解析（临时副本目录里没有贴图）
    osg::Node* converted = converter.convert(scene, PathUtils::toUtf8(basePath));
    if (!converted)
        Logger::warn(QStringLiteral("assimp scene conversion failed: %1").arg(filePath));
    return converted;
}

void ModelLoader::calculateModelInfo(osg::Node* node, const QString& filePath, const QString& loaderUsed)
{
    const QFileInfo fileInfo(filePath);

    m_modelInfo            = ModelInfo();
    m_modelInfo.fileName   = fileInfo.fileName();
    m_modelInfo.filePath   = filePath;
    m_modelInfo.format     = fileInfo.suffix().toUpper();
    m_modelInfo.fileSize   = fileInfo.size();
    m_modelInfo.loaderUsed = loaderUsed;

    countGeometry(node, m_modelInfo.vertexCount, m_modelInfo.faceCount,
                  m_modelInfo.meshCount, m_modelInfo.materialCount, m_modelInfo.textureCount);

    osg::ComputeBoundsVisitor cbv;
    node->accept(cbv);
    const osg::BoundingBox bb = cbv.getBoundingBox();
    m_modelInfo.boundingBoxMinX  = bb.xMin();
    m_modelInfo.boundingBoxMinY  = bb.yMin();
    m_modelInfo.boundingBoxMinZ  = bb.zMin();
    m_modelInfo.boundingBoxMaxX  = bb.xMax();
    m_modelInfo.boundingBoxMaxY  = bb.yMax();
    m_modelInfo.boundingBoxMaxZ  = bb.zMax();
    m_modelInfo.boundingBoxSizeX = bb.xMax() - bb.xMin();
    m_modelInfo.boundingBoxSizeY = bb.yMax() - bb.yMin();
    m_modelInfo.boundingBoxSizeZ = bb.zMax() - bb.zMin();
}

void ModelLoader::countGeometry(osg::Node* node, int& vertexCount, int& faceCount,
                                int& meshCount, int& materialCount, int& textureCount)
{
    if (!node)
        return;

    class CountVisitor : public osg::NodeVisitor
    {
    public:
        CountVisitor()
            : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
        {
        }

        void apply(osg::Geode& geode) override
        {
            for (unsigned int i = 0; i < geode.getNumDrawables(); ++i)
            {
                osg::Geometry* geom = geode.getDrawable(i)->asGeometry();
                if (!geom)
                    continue;

                meshCount++;
                if (geom->getVertexArray())
                    vertexCount += geom->getVertexArray()->getNumElements();

                for (unsigned int p = 0; p < geom->getNumPrimitiveSets(); ++p)
                {
                    osg::PrimitiveSet* ps = geom->getPrimitiveSet(p);
                    switch (ps->getMode())
                    {
                    case GL_TRIANGLES:
                        faceCount += ps->getNumIndices() / 3;
                        break;
                    case GL_TRIANGLE_STRIP:
                    case GL_TRIANGLE_FAN:
                        faceCount += static_cast<int>(ps->getNumIndices()) - 2;
                        break;
                    case GL_QUADS:
                        faceCount += ps->getNumIndices() / 4 * 2;
                        break;
                    case GL_POLYGON:
                        faceCount++;
                        break;
                    default:
                        faceCount++;
                        break;
                    }
                }

                osg::StateSet* ss = geom->getStateSet();
                if (ss)
                {
                    if (ss->getAttribute(osg::StateAttribute::MATERIAL))
                        materialCount++;
                    if (ss->getTextureAttribute(0, osg::StateAttribute::TEXTURE))
                        textureCount++;
                }
            }
            traverse(geode);
        }

        int vertexCount   = 0;
        int faceCount     = 0;
        int meshCount     = 0;
        int materialCount = 0;
        int textureCount  = 0;
    };

    CountVisitor cv;
    node->accept(cv);

    vertexCount   = cv.vertexCount;
    faceCount     = cv.faceCount;
    meshCount     = cv.meshCount;
    materialCount = cv.materialCount;
    textureCount  = cv.textureCount;
}

QStringList ModelLoader::getSupportedFormats()
{
    return FormatRegistry::importExtensions(FileCategory::Model);
}

QStringList ModelLoader::getSupportedFormatsFilter()
{
    QStringList filters;
    filters << QObject::tr("All Supported Formats (%1)")
                   .arg(FormatRegistry::globPatterns(FileCategory::Model).join(QLatin1Char(' ')));
    filters << QObject::tr("OSG Native (*.osg *.osgb *.osgt *.osgx *.ive)");
    filters << QObject::tr("Wavefront OBJ (*.obj)");
    filters << QObject::tr("3D Studio (*.3ds)");
    filters << QObject::tr("COLLADA (*.dae)");
    filters << QObject::tr("Autodesk FBX (*.fbx)");
    filters << QObject::tr("glTF (*.gltf *.glb)");
    filters << QObject::tr("STL (*.stl)");
    filters << QObject::tr("Stanford PLY (*.ply)");
    filters << QObject::tr("All Files (*)");
    return filters;
}

namespace {

QString normalizeExt(const QString& extension)
{
    return extension.startsWith(QLatin1Char('.')) ? extension.mid(1).toLower()
                                                   : extension.toLower();
}

} // namespace

bool ModelLoader::isOSGFormat(const QString& extension)
{
    return FormatRegistry::importExtensionsByLoader(QStringLiteral("OSG"))
        .contains(normalizeExt(extension));
}

bool ModelLoader::isAssimpFormat(const QString& extension)
{
    return FormatRegistry::importExtensionsByLoader(QStringLiteral("Assimp"))
        .contains(normalizeExt(extension));
}
