#pragma once

#include <QString>
#include <QStringList>

// 图片格式转换（基于 Qt 的 QImageReader/QImageWriter）。
// 无状态：所有方法为静态，可直接在工作线程调用。
class ImageConverter
{
public:
    // QImageWriter 实际支持、且界面上可选的导出格式
    static QStringList getExportFormats();

    // 打开对话框过滤器
    static QStringList getImportFormatsFilter();

    // 返回空字符串表示成功，否则为失败原因
    static QString convertFile(const QString& inputPath,
                               const QString& outputFormat,
                               const QString& outputPath);
};
