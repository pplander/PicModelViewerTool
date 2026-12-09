#pragma once

#include <QObject>
#include <QString>
#include <QStringList>

#include <atomic>

#include "core/FormatRegistry.h"

// 一次批量转换任务的完整描述（值语义，可安全跨线程拷贝）
struct ConvertTask
{
    QStringList  files;
    QString      outputFormat;      // 目标扩展名，小写无点
    QString      outputDir;
    FileCategory category = FileCategory::Unknown;
    bool         overwriteExisting = true;
};

// 在工作线程中串行执行批量转换：
// - 通过信号回报进度，UI 线程保持响应
// - 支持随时取消（cancel() 线程安全）
// 使用方式：moveToThread 后由线程启动信号驱动 run()，主线程只接收信号。
class ConvertWorker : public QObject
{
    Q_OBJECT

public:
    explicit ConvertWorker(QObject* parent = nullptr);

    // 线程安全：置位取消标记，当前文件处理完即停止
    void cancel();

public slots:
    void run(const ConvertTask& task);

signals:
    void progress(int current, int total, const QString& fileName);
    void fileFinished(const QString& fileName, const QString& error);  // error 为空表示成功
    void finished(int okCount, int failCount, const QStringList& failures);

private:
    static QString convertOne(const ConvertTask& task, const QString& inputPath, const QString& outputPath);

    std::atomic<bool> m_cancelled{ false };
};
