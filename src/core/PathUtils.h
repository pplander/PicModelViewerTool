#pragma once

#include <QString>

#include <string>

// 路径与编码工具：集中处理输出路径生成、目录创建，以及
// OSG（本地 8bit）与 Assimp/GDAL（UTF-8）对中文路径的不同要求。
namespace PathUtils
{
// 输出路径：<outputDir>/<inputBaseName>.<outputExt>
QString outputPathFor(const QString& inputPath, const QString& outputDir, const QString& outputExt);

// 确保 filePath 的父目录存在；失败返回 false
bool ensureParentDirectory(const QString& filePath);

// 是否含非 ASCII 字符（中文路径探测）
bool containsNonAscii(const QString& text);

// 第三方库编码适配
std::string toLocal8Bit(const QString& text);
std::string toUtf8(const QString& text);
} // namespace PathUtils
