#pragma once

#include <QString>
#include <QStringList>

#include <osg/Node>

// 模型格式导出（OSG 写盘 / Assimp 导出）。
// 无状态：所有方法为静态，可直接在工作线程调用。
class ModelConverter
{
public:
    static QStringList getOSGExportFormats();
    static QStringList getAssimpExportFormats();
    static QStringList getAllExportFormats();
    static QStringList getExportFormatsFilter();

    static bool isOSGExportFormat(const QString& format);
    static bool isAssimpExportFormat(const QString& format);

    // 返回空字符串表示成功，否则为失败原因
    static QString convertFile(const QString& inputPath,
                               const QString& outputFormat,
                               const QString& outputPath);

private:
    static bool exportWithOSG(osg::Node* node, const QString& outputPath);
    static bool exportWithAssimp(const QString& inputPath,
                                 const QString& outputPath,
                                 const QString& format);
};
