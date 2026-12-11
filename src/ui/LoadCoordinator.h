#pragma once

#include <QString>

#include "loader/ModelLoader.h"   // ModelInfo / ModelLoadResult

// 一次“打开 / 导入”的批次状态：文件计数、主文件、错误信息与场景写入进度。
// 模型、栅格、矢量三条异步流程的结果都汇到这里，主窗口只读取汇总值刷新界面，
// 不再各自维护一套计数器。
class LoadCoordinator
{
public:
    struct Options
    {
        bool append   = false;   // 导入：追加到现有场景
        bool silent   = false;   // 静默加载（prev/next，不弹窗）
        bool navigate = true;    // 是否更新目录导航与最近文件
    };

    // 开始一个新批次（计数清零）。本次要加载的文件数稍后用 setTotal 设定。
    void begin(const Options& options);
    void setTotal(int totalFiles) { m_total = totalFiles; }
    void reset();
    void markFinished() { m_active = false; }
    bool isActive() const { return m_active; }

    const Options& options() const { return m_options; }
    // 场景是否追加由具体批次决定（导入到非空场景才追加）
    void setAppend(bool append) { m_options.append = append; }

    // 被忽略的文件数（类别不符 / 导入不支持）
    void noteSkipped(int count);
    int  skipped() const { return m_skipped; }

    // 模型结果：累计统计并返回该结果是否应替换场景（false = 追加到现有场景）
    bool recordModelResult(const ModelLoadResult& result);
    void markSceneReady() { m_sceneReady = true; }
    bool sceneReady() const { return m_sceneReady; }
    // 模型 / 栅格流程的结果是否已全部到达
    bool allResultsArrived() const { return m_total > 0 && m_finished >= m_total; }

    // 栅格：单个结果，成功与否决定后续收尾
    void recordRasterResult(bool ok, const QString& filePath, const QString& error);
    // 矢量：多文件在回调里合并，这里只统计成功/失败
    void recordVectorResult(bool ok, const QString& filePath, const QString& error);

    int  loaded() const { return m_loaded; }
    int  failed() const { return m_failed; }
    QString primaryPath() const { return m_primaryPath; }
    QString firstError() const { return m_firstError; }
    const ModelInfo& primaryInfo() const { return m_primaryInfo; }
    int  vertexCount() const { return m_vertexCount; }
    int  faceCount() const { return m_faceCount; }

private:
    void recordLoaded(const QString& filePath);
    void recordFailure(const QString& error);

    bool     m_active = false;
    Options  m_options;

    int      m_total = 0;
    int      m_finished = 0;
    int      m_loaded = 0;
    int      m_failed = 0;
    int      m_skipped = 0;

    bool     m_sceneReady = false;
    int      m_vertexCount = 0;
    int      m_faceCount = 0;
    qint64   m_fileSize = 0;

    QString  m_primaryPath;
    QString  m_firstError;
    ModelInfo m_primaryInfo;
};
