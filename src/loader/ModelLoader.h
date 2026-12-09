#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <osg/Node>
#include <osg/ref_ptr>

// 模型统计信息（文件级汇总 + 包围盒）
struct ModelInfo
{
    QString fileName;
    QString filePath;
    QString format;
    qint64  fileSize = 0;

    int vertexCount = 0;
    int faceCount = 0;
    int meshCount = 0;
    int materialCount = 0;
    int textureCount = 0;

    double boundingBoxMinX = 0, boundingBoxMinY = 0, boundingBoxMinZ = 0;
    double boundingBoxMaxX = 0, boundingBoxMaxY = 0, boundingBoxMaxZ = 0;
    double boundingBoxSizeX = 0, boundingBoxSizeY = 0, boundingBoxSizeZ = 0;

    bool hasAnimation = false;
    int  animationCount = 0;

    QString loaderUsed;   // "OSG" / "Assimp"
};

// 一次加载的完整结果（值语义，可跨线程通过信号传递）
struct ModelLoadResult
{
    osg::ref_ptr<osg::Node> node;
    ModelInfo               info;
    QString                 filePath;
    QString                 error;      // 空字符串表示成功

    bool isValid() const { return node.valid(); }
};

Q_DECLARE_METATYPE(ModelLoadResult)

// 模型加载：优先 osgDB，失败回退 Assimp。
// 每次调用独立构造实例即可（不依赖共享状态），可在工作线程中使用。
class ModelLoader : public QObject
{
    Q_OBJECT

public:
    explicit ModelLoader(QObject* parent = nullptr);

    // 加载并返回完整结果（不抛异常，失败时 result.error 非空）
    ModelLoadResult loadResult(const QString& filePath);

    // 兼容旧接口：返回节点所有权（1 个引用），统计信息通过 getModelInfo() 获取
    osg::Node* loadFile(const QString& filePath);
    ModelInfo  getModelInfo() const { return m_modelInfo; }

    // 格式查询（统一委托 FormatRegistry）
    static QStringList getSupportedFormats();
    static QStringList getSupportedFormatsFilter();
    static bool        isOSGFormat(const QString& extension);
    static bool        isAssimpFormat(const QString& extension);

signals:
    void loadFinished(bool success, const QString& message);

private:
    osg::Node* loadWithOSG(const QString& filePath);
    osg::Node* loadWithAssimp(const QString& filePath);

    void calculateModelInfo(osg::Node* node, const QString& filePath, const QString& loaderUsed);

    static void countGeometry(osg::Node* node, int& vertexCount, int& faceCount,
                              int& meshCount, int& materialCount, int& textureCount);

    ModelInfo m_modelInfo;
};
