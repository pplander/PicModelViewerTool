#include "loader/AsyncModelLoader.h"

#include "core/Logger.h"

#include <QMetaObject>
#include <QMutexLocker>
#include <QThread>

AsyncModelLoader::AsyncModelLoader(QObject* parent)
    : QObject(parent)
{
    qRegisterMetaType<ModelLoadResult>("ModelLoadResult");

    m_thread = new QThread;
    m_thread->setObjectName(QStringLiteral("ModelLoaderThread"));

    m_loader = new ModelLoader;   // 无线程亲缘，随后 moveToThread
    m_loader->moveToThread(m_thread);

    connect(m_thread, &QThread::started, this, &AsyncModelLoader::processQueue);
    connect(m_thread, &QThread::finished, m_loader, &QObject::deleteLater);

    m_thread->start();
}

AsyncModelLoader::~AsyncModelLoader()
{
    m_shuttingDown.store(true);
    cancel();

    m_thread->quit();
    if (!m_thread->wait(15000))
    {
        Logger::warn(QStringLiteral("Model loader thread did not finish in time"));
        m_thread->terminate();
        m_thread->wait(2000);
    }
    m_loader = nullptr;
}

bool AsyncModelLoader::isBusy() const
{
    QMutexLocker lock(&m_mutex);
    return m_busy;
}

QString AsyncModelLoader::currentPath() const
{
    QMutexLocker lock(&m_mutex);
    if (!m_activePath.isEmpty())
        return m_activePath;
    return m_queue.isEmpty() ? QString() : m_queue.first();
}

void AsyncModelLoader::requestLoad(const QString& filePath)
{
    if (filePath.isEmpty() || m_shuttingDown.load())
        return;

    bool needKick = false;
    {
        QMutexLocker lock(&m_mutex);
        // 同一路径重复请求直接忽略；不同路径排队（加载是串行的）
        if (m_activePath == filePath || m_queue.contains(filePath))
            return;
        m_queue.append(filePath);
        needKick = !m_busy;
        m_cancelRequested.store(false);
    }

    if (needKick)
        QMetaObject::invokeMethod(this, &AsyncModelLoader::processQueue, Qt::QueuedConnection);
}

void AsyncModelLoader::cancel()
{
    bool wasBusy = false;
    {
        QMutexLocker lock(&m_mutex);
        m_queue.clear();
        m_cancelRequested.store(true);
        wasBusy = m_busy;
    }
    if (wasBusy)
        Logger::info(QStringLiteral("Model loading cancelled by user"));
}

void AsyncModelLoader::processQueue()
{
    QThread* workerThread = m_thread;
    const bool onWorkerThread = (QThread::currentThread() == workerThread);

    // 在 GUI 线程被调用时，转投到工作线程执行，保证加载真正离开 UI 线程
    if (onWorkerThread == false)
    {
        QMetaObject::invokeMethod(m_loader, [this]() { processQueue(); }, Qt::QueuedConnection);
        return;
    }

    for (;;)
    {
        QString path;
        {
            QMutexLocker lock(&m_mutex);
            if (m_queue.isEmpty() || m_shuttingDown.load())
            {
                m_activePath.clear();
                m_busy = false;
                break;
            }
            path = m_queue.takeFirst();
            m_activePath = path;
            m_busy = true;
        }
        setBusy(true);
        emit loadStarted(path);

        const ModelLoadResult result = m_loader->loadResult(path);

        const bool cancelled = m_cancelRequested.load() || m_shuttingDown.load();
        {
            QMutexLocker lock(&m_mutex);
            m_activePath.clear();
            m_busy = !m_queue.isEmpty() && !cancelled;
        }

        if (cancelled)
        {
            Logger::info(QStringLiteral("Discarded load result: %1").arg(path));
            if (onWorkerThread)
                emit loadCancelled();
        }
        else
        {
            emit loadResultReady(result);
        }

        setBusy(isBusy());
        if (!isBusy())
            break;
    }

    if (onWorkerThread)
        setBusy(false);
}

void AsyncModelLoader::setBusy(bool busy)
{
    // 信号可能从工作线程发出，连接方（界面）会自动排队到主线程
    emit busyChanged(busy);
}
