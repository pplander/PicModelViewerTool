#include "ui/LoadCoordinator.h"

#include <QCoreApplication>
#include <QFileInfo>

namespace
{
// 复用 MainWindow 上下文里已有的翻译条目（这些兜底文案原本写在 MainWindow 中）。
// 必须直接写 QCoreApplication::translate(...)：lupdate 不识别自定义包装函数，
// 包装转发会让条目在 .ts 里变成 vanished，lrelease 不编译，界面回落英文。
} // namespace

void LoadCoordinator::begin(const Options& options)
{
    m_active = true;
    m_options = options;
    m_total = 0;
    m_finished = 0;
    m_loaded = 0;
    m_failed = 0;
    m_skipped = 0;
    m_sceneReady = false;
    m_vertexCount = 0;
    m_faceCount = 0;
    m_fileSize = 0;
    m_primaryPath.clear();
    m_firstError.clear();
    m_primaryInfo = ModelInfo();
}

void LoadCoordinator::reset()
{
    begin(Options());
    m_active = false;
}

void LoadCoordinator::noteSkipped(int count)
{
    if (count > 0)
        m_skipped += count;
}

void LoadCoordinator::recordLoaded(const QString& filePath)
{
    ++m_finished;
    ++m_loaded;
    if (m_primaryPath.isEmpty())
        m_primaryPath = filePath;
}

void LoadCoordinator::recordFailure(const QString& error)
{
    ++m_finished;
    ++m_failed;
    if (m_firstError.isEmpty())
        m_firstError = error;
}

bool LoadCoordinator::recordModelResult(const ModelLoadResult& result)
{
    // 防御：没有批次上下文（例如实现变动导致的意外结果）按单文件处理
    if (!m_active)
    {
        begin(Options());
        m_total = 1;
    }

    if (!result.isValid())
    {
        recordFailure(result.error.isEmpty()
                          ? QCoreApplication::translate("MainWindow", "Failed to load: %1")
                                .arg(QFileInfo(result.filePath).fileName())
                          : result.error);
        return false;
    }

    ++m_finished;
    ++m_loaded;
    m_vertexCount += result.info.vertexCount;
    m_faceCount   += result.info.faceCount;
    m_fileSize    += result.info.fileSize;

    if (m_primaryPath.isEmpty())
    {
        m_primaryPath = result.filePath;
        m_primaryInfo = result.info;
    }

    // 第一个结果替换场景（打开语义），其余追加；导入时全部追加
    return !m_sceneReady && !m_options.append;
}

void LoadCoordinator::recordRasterResult(bool ok, const QString& filePath, const QString& error)
{
    if (!ok)
    {
        recordFailure(error);
        return;
    }
    recordLoaded(filePath);
}

void LoadCoordinator::recordVectorResult(bool ok, const QString& filePath, const QString& error)
{
    // 矢量的完成度由调用方用 remaining 计数判断，这里不改动 m_finished
    if (!ok)
    {
        ++m_failed;
        if (m_firstError.isEmpty())
            m_firstError = error;
        return;
    }
    ++m_loaded;
    if (m_primaryPath.isEmpty())
        m_primaryPath = filePath;
}
