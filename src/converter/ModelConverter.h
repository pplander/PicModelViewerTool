#pragma once

#include <QString>
#include <QStringList>

#include <osg/Node>

// 模型格式导出（OSG 写盘 / Assimp 导出）。
// 无状态：所有方法为静态，可直接在工作线程调用。
class ModelConverter
{
public:
    // 可导出的格式：OSG 侧按已安装插件筛选，Assimp 侧按 Assimp::Exporter
    // 的实际格式表枚举（不再用硬编码清单）。
    static QStringList getOSGExportFormats();
    static QStringList getAssimpExportFormats();
    static QStringList getAllExportFormats();
    static QStringList getExportFormatsFilter();

    // 场景导出对话框过滤器：OSG 直写组 + Assimp 导出组 + All Files
    static QString sceneExportFilter();

    static bool isOSGExportFormat(const QString& format);
    static bool isAssimpExportFormat(const QString& format);

    // 返回空字符串表示成功，否则为失败原因
    static QString convertFile(const QString& inputPath,
                               const QString& outputFormat,
                               const QString& outputPath);

    // 内存中的场景直接写盘：按扩展名分派到 OSG 写盘或 Assimp 导出。
    // Assimp 只能从文件导出，会先落一份临时 .obj 中继（仅几何与材质名，
    // 不携带纹理文件）。返回空字符串表示成功。
    static QString exportNode(osg::Node* node, const QString& outputPath);

private:
    static bool exportWithOSG(osg::Node* node, const QString& outputPath);
    static bool exportWithAssimp(const QString& inputPath,
                                 const QString& outputPath,
                                 const QString& format);
    static bool exportNodeWithAssimp(osg::Node* node,
                                     const QString& outputPath,
                                     const QString& format);
};
