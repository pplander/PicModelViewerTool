#include "converter/ConvertWorker.h"

#include "converter/ImageConverter.h"
#include "converter/ModelConverter.h"
#include "converter/RasterConverter.h"
#include "converter/VectorConverter.h"
#include "core/GdalInit.h"
#include "core/Logger.h"
#include "core/PathUtils.h"

#include <QFileInfo>

ConvertWorker::ConvertWorker(QObject* parent)
    : QObject(parent)
{
}

void ConvertWorker::cancel()
{
    m_cancelled.store(true);
}

QString ConvertWorker::convertOne(const ConvertTask& task,
                                  const QString& inputPath,
                                  const QString& outputPath)
{
    switch (task.category)
    {
    case FileCategory::Model:
        return ModelConverter::convertFile(inputPath, task.outputFormat, outputPath);
    case FileCategory::Image:
        return ImageConverter::convertFile(inputPath, task.outputFormat, outputPath);
    case FileCategory::Raster:
        ensureGdalRegistered();
        return RasterConverter::convertFile(inputPath, task.outputFormat, outputPath);
    case FileCategory::Vector:
        ensureGdalRegistered();
        return VectorConverter::convertFile(inputPath, task.outputFormat, outputPath);
    default:
        return QObject::tr("Unsupported file category");
    }
}

void ConvertWorker::run(const ConvertTask& task)
{
    m_cancelled.store(false);

    int       okCount   = 0;
    int       failCount = 0;
    QStringList failures;
    const int total = task.files.size();

    if (total == 0)
    {
        emit finished(0, 0, failures);
        return;
    }

    Logger::info(QStringLiteral("batch convert started: %1 file(s) -> *.%2 in %3")
                     .arg(total).arg(task.outputFormat, task.outputDir));

    for (int i = 0; i < total; ++i)
    {
        if (m_cancelled.load())
        {
            Logger::warn(QStringLiteral("batch convert cancelled after %1/%2").arg(i).arg(total));
            break;
        }

        const QString& inputPath = task.files[i];
        const QString  fileName  = QFileInfo(inputPath).fileName();

        emit progress(i + 1, total, fileName);

        const QString outputPath = PathUtils::outputPathFor(inputPath, task.outputDir, task.outputFormat);

        if (!task.overwriteExisting && QFileInfo::exists(outputPath))
        {
            ++failCount;
            failures << QObject::tr("%1: output already exists").arg(fileName);
            emit fileFinished(fileName, QObject::tr("output already exists"));
            continue;
        }

        PathUtils::ensureParentDirectory(outputPath);

        const QString error = convertOne(task, inputPath, outputPath);
        if (error.isEmpty())
        {
            ++okCount;
        }
        else
        {
            ++failCount;
            failures << QStringLiteral("%1: %2").arg(fileName, error);
            Logger::warn(QStringLiteral("convert failed: %1 -> %2").arg(inputPath, error));
        }

        emit fileFinished(fileName, error);
    }

    Logger::info(QStringLiteral("batch convert finished: %1 ok, %2 failed").arg(okCount).arg(failCount));
    emit finished(okCount, failCount, failures);
}
