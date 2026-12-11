#pragma once

#include <QMutex>
#include <QObject>
#include <QStringList>
#include <QVector>

#include <atomic>
#include <memory>

#include "core/GdalVectorData.h"
#include "loader/GdalRasterLoader.h"

class QThread;

// 栅格加载结果（含 osg::Image 与元数据）
struct RasterLoadResult
{
    QString          filePath;
    osg::ref_ptr<osg::Image> image;
    GdalRasterMeta   meta;
    QString          error;

    bool isValid() const { return image.valid(); }
};

// 矢量加载结果（shared_ptr 便于跨线程投递，主线程再接管所有权）
struct VectorLoadResult
{
    QString                         filePath;
    std::shared_ptr<GdalVectorData> data;
    QString                         error;

    bool isValid() const { return data != nullptr; }
};

Q_DECLARE_METATYPE(RasterLoadResult)
Q_DECLARE_METATYPE(VectorLoadResult)

// 异步栅格 / 矢量加载器：GDAL 打开大 GeoTIFF 或复杂矢量可能耗时数秒，
// 放到独立线程执行，主线程只负责界面反馈，避免打开文件时窗口“假死”。
// 与 AsyncModelLoader 一致：所有请求在同一后台线程串行执行（GDAL 全局
// 注册表不是线程安全的）。
class AsyncGdalLoader : public QObject
{
    Q_OBJECT

public:
    explicit AsyncGdalLoader(QObject* parent = nullptr);
    ~AsyncGdalLoader() override;

    bool isBusy() const;

public slots:
    void requestRaster(const QString& filePath);
    void requestVector(const QString& filePath);
    // 取消：清空队列并丢弃正在加载的结果
    void cancel();

signals:
    void rasterReady(const RasterLoadResult& result);
    void vectorReady(const VectorLoadResult& result);
    void busyChanged(bool busy);

private:
    struct Job
    {
        QString path;
        bool    raster = true;
    };

    void enqueue(const QString& filePath, bool raster);
    void processQueue();
    void setBusy(bool busy);

    QThread*  m_thread = nullptr;
    QObject*  m_worker = nullptr;   // 工作线程内的调用目标

    mutable QMutex   m_mutex;
    QVector<Job>     m_queue;
    bool             m_busy = false;
    std::atomic<bool> m_cancelRequested{ false };
    std::atomic<bool> m_shuttingDown{ false };
};
