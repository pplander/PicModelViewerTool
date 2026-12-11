#include "loader/AsyncGdalLoader.h"

#include "core/Logger.h"
#include "loader/GdalVectorLoader.h"

#include <QMetaObject>
#include <QMutexLocker>
#include <QThread>

AsyncGdalLoader::AsyncGdalLoader(QObject* parent)
    : QObject(parent)
{
    qRegisterMetaType<RasterLoadResult>("RasterLoadResult");
    qRegisterMetaType<VectorLoadResult>("VectorLoadResult");

    m_thread = new QThread;
    m_thread->setObjectName(QStringLiteral("GdalLoaderThread"));

    // 工作对象只用于把调用切到后台线程，本身不持有状态
    m_worker = new QObject;
    m_worker->moveToThread(m_thread);

    connect(m_thread, &QThread::started, this, &AsyncGdalLoader::processQueue);
    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);

    m_thread->start();
}

AsyncGdalLoader::~AsyncGdalLoader()
{
    m_shuttingDown.store(true);
    cancel();

    m_thread->quit();
    if (!m_thread->wait(15000))
    {
        Logger::warn(QStringLiteral("GDAL loader thread did not finish in time"));
        m_thread->terminate();
        m_thread->wait(2000);
    }
    m_worker = nullptr;
    delete m_thread;
    m_thread = nullptr;
}

bool AsyncGdalLoader::isBusy() const
{
    QMutexLocker lock(&m_mutex);
    return m_busy;
}

void AsyncGdalLoader::requestRaster(const QString& filePath)
{
    enqueue(filePath, true);
}

void AsyncGdalLoader::requestVector(const QString& filePath)
{
    enqueue(filePath, false);
}

void AsyncGdalLoader::cancel()
{
    {
        QMutexLocker lock(&m_mutex);
        m_queue.clear();
        m_cancelRequested.store(true);
    }
}

void AsyncGdalLoader::enqueue(const QString& filePath, bool raster)
{
    if (filePath.isEmpty() || m_shuttingDown.load())
        return;

    bool needKick = false;
    {
        QMutexLocker lock(&m_mutex);
        for (const Job& job : m_queue)
        {
            if (job.path == filePath && job.raster == raster)
                return;   // 完全相同的请求不重复排队
        }
        m_queue.append(Job{ filePath, raster });
        needKick = !m_busy;
        m_cancelRequested.store(false);
    }

    if (needKick)
        QMetaObject::invokeMethod(this, &AsyncGdalLoader::processQueue, Qt::QueuedConnection);
}

void AsyncGdalLoader::processQueue()
{
    const bool onWorkerThread = (QThread::currentThread() == m_thread);

    // 在 GUI 线程被调用时，转投到工作线程执行
    if (!onWorkerThread)
    {
        QMetaObject::invokeMethod(m_worker, [this]() { processQueue(); }, Qt::QueuedConnection);
        return;
    }

    for (;;)
    {
        Job job;
        {
            QMutexLocker lock(&m_mutex);
            if (m_queue.isEmpty() || m_shuttingDown.load())
            {
                m_busy = false;
                break;
            }
            job = m_queue.takeFirst();
            m_busy = true;
        }
        setBusy(true);

        const bool cancelledAtStart = m_cancelRequested.load();
        if (!cancelledAtStart)
        {
            if (job.raster)
            {
                RasterLoadResult result;
                result.filePath = job.path;
                result.image = GdalRasterLoader::load(job.path, &result.meta, &result.error);

                const bool cancelled = m_cancelRequested.load() || m_shuttingDown.load();
                if (cancelled)
                    Logger::info(QStringLiteral("Discarded raster load result: %1").arg(job.path));
                else
                    emit rasterReady(result);
            }
            else
            {
                VectorLoadResult result;
                result.filePath = job.path;
                std::unique_ptr<GdalVectorData> loaded =
                    GdalVectorLoader::load(job.path, &result.error);
                if (loaded)
                    result.data = std::shared_ptr<GdalVectorData>(std::move(loaded));

                const bool cancelled = m_cancelRequested.load() || m_shuttingDown.load();
                if (cancelled)
                    Logger::info(QStringLiteral("Discarded vector load result: %1").arg(job.path));
                else
                    emit vectorReady(result);
            }
        }

        bool more = false;
        {
            QMutexLocker lock(&m_mutex);
            more = !m_queue.isEmpty() && !m_cancelRequested.load() && !m_shuttingDown.load();
            m_busy = more;
        }
        setBusy(more);
        if (!more)
            break;
    }

    setBusy(false);
}

void AsyncGdalLoader::setBusy(bool busy)
{
    // 信号可能从工作线程发出，连接方（界面）会自动排队到主线程
    emit busyChanged(busy);
}
