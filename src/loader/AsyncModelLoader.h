#pragma once

#include <QMutex>
#include <QObject>
#include <QStringList>

#include <atomic>

#include "loader/ModelLoader.h"

class QThread;

// 异步模型加载器：把耗时的 osgDB/Assimp 解析放到独立线程，
// 主线程只负责界面反馈，避免大模型加载期间窗口“假死”。
// 所有请求在同一后台线程串行执行（osgDB 插件注册不是线程安全的）。
class AsyncModelLoader : public QObject
{
    Q_OBJECT

public:
    explicit AsyncModelLoader(QObject* parent = nullptr);
    ~AsyncModelLoader() override;

    bool isBusy() const;
    // 当前排队/正在加载的文件（无则为空）
    QString currentPath() const;

public slots:
    // 请求加载（重复请求会排队，相同路径的连续请求会被合并）
    void requestLoad(const QString& filePath);
    // 取消：清空队列并丢弃正在加载的结果
    void cancel();

signals:
    void loadStarted(const QString& filePath);
    void loadResultReady(const ModelLoadResult& result);
    void loadCancelled();
    void busyChanged(bool busy);

private slots:
    void processQueue();

private:
    void setBusy(bool busy);

    QThread*            m_thread = nullptr;
    ModelLoader*        m_loader = nullptr;

    mutable QMutex      m_mutex;
    QStringList         m_queue;
    QString             m_activePath;
    bool                m_busy = false;
    std::atomic<bool>   m_cancelRequested{ false };
    std::atomic<bool>   m_shuttingDown{ false };
};
