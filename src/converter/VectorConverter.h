#pragma once

#include <QList>
#include <QString>
#include <QStringList>

// 矢量数据格式转换（GDAL/OGR）。
// 无状态：所有方法为静态，可直接在工作线程调用。
class VectorConverter
{
public:
    struct FormatInfo
    {
        QString label;
        QString extension;
        QString driver;   // GDAL/OGR 驱动短名，例如 "ESRI Shapefile"
    };

    static QList<FormatInfo> getExportFormats();
    static QStringList       getImportFormatsFilter();

    // 返回空字符串表示成功，否则为失败原因
    static QString convertFile(const QString& inputPath,
                               const QString& outputFormat,
                               const QString& outputPath);

private:
    static QString driverFromExt(const QString& ext);
};
