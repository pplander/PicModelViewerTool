// 打开/关闭/加载分发、最近文件与拖放
// 由 MainWindow.cpp 按职责拆分（纯成员函数搬迁，无逻辑改动）

#include "ui/MainWindow.h"
#include "render/OSGWidget.h"
#include "loader/ModelLoader.h"
#include "loader/AsyncModelLoader.h"
#include "ui/ModelInfoDock.h"
#include "ui/SceneTreeDock.h"
#include "ui/NodeEditorDock.h"
#include "ui/PreProcessDock.h"
#include "commands/EditCommand.h"
#include "core/FormatRegistry.h"
#include "core/I18nManager.h"
#include "core/Logger.h"
#include "core/PathUtils.h"
#include "core/SettingsService.h"
#include "ui/WelcomeWidget.h"
#include "ui/BatchConvertDialog.h"
#include "ui/ImageViewerWidget.h"
#include "ui/VectorViewerWidget.h"
#include "loader/GdalRasterLoader.h"
#include "loader/GdalVectorLoader.h"
#include "core/GdalVectorData.h"

#include <QFileDialog>
#include <QMessageBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QScreen>
#include <QImage>
#include <QSettings>
#include <QApplication>
#include <QOpenGLWidget>
#include <QMenu>
#include <QFile>
#include <QFrame>
#include <QDir>
#include <QDirIterator>
#include <QBuffer>
#include <QPainter>
#include <QSvgRenderer>
#include <QTimer>
#include <QFileInfo>
#include <QSet>
#include <QUrl>
#include <cstring>

#include <osgDB/ReadFile>
#include <osgDB/WriteFile>
#include <osg/Image>
#include <osg/Node>
#include <osg/Group>

void MainWindow::openFile()
{
    const QString filter = allSupportedFilter();
    QString filePath = QFileDialog::getOpenFileName(this,
        tr("Open File"), SettingsService::lastDirectory(QStringLiteral("open")), filter);

    if (!filePath.isEmpty())
        loadModel(filePath);
}

void MainWindow::closeModel()
{
    if (m_loading)
        return;

    m_undoStack->clear();

    // 统一清空所有视图（保留任何一页都不会发生）
    clearOtherViewers(PageWelcome);

    m_currentFilePath.clear();
    m_dirFiles.clear();
    m_currentFileIndex = -1;
    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(tr("Ready"));
    m_stats = StatsSnapshot();
    updateStatsLabels();
    m_fileIndexLabel->setText("");
    setWindowTitle("PicModelViewer");
    updateFileNavState();

    // Switch back to welcome page
    m_stackWidget->setCurrentIndex(PageWelcome);
}

void MainWindow::loadModel(const QString& filePath)
{
    // 已有加载在跑：丢弃本次请求（导航按钮已禁用）
    if (m_loading)
    {
        m_silentLoad = false;
        return;
    }

    const QString ext = QFileInfo(filePath).suffix().toLower();

    m_loading = true;
    m_pendingFilePath = filePath;
    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(tr("Loading..."));
    m_prevFileAction->setEnabled(false);
    m_nextFileAction->setEnabled(false);

    // 分发统一走 FormatRegistry，与打开对话框/批量转换共用一套格式知识
    bool ok = false;
    switch (FormatRegistry::categoryOf(ext))
    {
    case FileCategory::Vector:
        ok = doLoadVector(filePath);
        break;
    case FileCategory::Raster:
        ok = doLoadRaster(filePath);
        break;
    case FileCategory::Image:
        ok = doLoadImage(filePath);
        break;
    case FileCategory::Model:
    case FileCategory::Unknown:
        doLoadModel(filePath);
        return;   // 异步：完成后由 onModelLoadFinished 收尾
    }

    finishLoad(ok ? filePath : QString());
}

void MainWindow::doLoadModel(const QString& filePath)
{
    // 清空节点编辑器/场景树，避免指向即将被替换的旧场景
    m_nodeEditorDock->setNode(nullptr);
    m_sceneTreeDock->clearTree();
    m_asyncLoader->requestLoad(filePath);
}

void MainWindow::onModelLoadFinished(const ModelLoadResult& result)
{
    applyModelResult(result);
}

void MainWindow::applyModelResult(const ModelLoadResult& result)
{
    m_loading = false;
    m_pendingFilePath.clear();

    if (!result.isValid())
    {
        const QString msg = result.error.isEmpty()
                                ? tr("Failed to load: %1").arg(QFileInfo(result.filePath).fileName())
                                : result.error;
        m_statusLabel->setStyleSheet("color: #ff6b6b; font-weight: bold;");
        m_statusLabel->setText(msg);

        if (!m_silentLoad)
            QMessageBox::warning(this, tr("Error"), msg);

        QTimer::singleShot(4000, this, [this]() { m_statusLabel->setStyleSheet(QString()); });

        m_silentLoad = false;
        updateFileNavState();
        return;
    }

    m_osgWidget->setSceneData(result.node.get());
    m_nodeEditorDock->setNode(nullptr);

    const ModelInfo& info = result.info;
    m_modelInfoDock->updateInfo(info);
    m_stats.kind = StatsSnapshot::Model;
    m_stats.a = info.vertexCount;
    m_stats.b = info.faceCount;
    m_stats.extra.clear();
    updateStatsLabels();

    m_currentFilePath = result.filePath;
    setWindowTitle(QString("PicModelViewer - %1").arg(QFileInfo(result.filePath).fileName()));

    showPage(PageModel);

    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(tr("Loaded: %1").arg(QFileInfo(result.filePath).fileName()));

    finishLoad(result.filePath);
}

bool MainWindow::doLoadImage(const QString& filePath)
{
    osg::ref_ptr<osg::Image> image = osgDB::readImageFile(PathUtils::toLocal8Bit(filePath));
    if (!image.valid())
    {
        // 回退：用 QImage 读取后在内存里转 RGBA
        QImage qimg(filePath);
        if (qimg.isNull())
        {
            m_statusLabel->setText(tr("Failed to load image: %1").arg(QFileInfo(filePath).fileName()));
            return false;
        }
        const QImage rgba = qimg.convertToFormat(QImage::Format_RGBA8888).mirrored(false, true);
        image = new osg::Image;
        image->allocateImage(rgba.width(), rgba.height(), 1, GL_RGBA, GL_UNSIGNED_BYTE);
        std::memcpy(image->data(), rgba.constBits(), static_cast<size_t>(rgba.sizeInBytes()));
        image->setPixelFormat(GL_RGBA);
    }

    showPage(PageImage);

    m_imageViewer->loadImage(image.get(), filePath);
    m_currentFilePath = filePath;
    setWindowTitle(QString("PicModelViewer - %1").arg(QFileInfo(filePath).fileName()));

    m_stats.kind = StatsSnapshot::Image;
    m_stats.a = image->s();
    m_stats.b = image->t();
    m_stats.extra.clear();
    updateStatsLabels();

    m_modelInfoDock->showImageInfo(filePath, image.get());
    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(tr("Loaded: %1").arg(QFileInfo(filePath).fileName()));
    return true;
}

bool MainWindow::doLoadRaster(const QString& filePath)
{
    GdalRasterMeta meta;
    QString err;
    osg::ref_ptr<osg::Image> image = GdalRasterLoader::load(filePath, &meta, &err);
    if (!image.valid())
    {
        m_statusLabel->setText(tr("Failed to load raster: %1")
                                   .arg(err.isEmpty() ? QFileInfo(filePath).fileName() : err));
        return false;
    }

    showPage(PageImage);

    m_imageViewer->loadImage(image.get(), filePath);
    m_currentFilePath = filePath;
    setWindowTitle(QString("PicModelViewer - %1").arg(QFileInfo(filePath).fileName()));

    m_stats.kind = StatsSnapshot::Raster;
    m_stats.a = meta.width;
    m_stats.b = meta.height;
    m_stats.c = meta.bandCount;
    m_stats.extra = meta.dataType;
    updateStatsLabels();

    m_modelInfoDock->showRasterInfo(filePath, meta, image.get());
    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(tr("Loaded raster: %1").arg(QFileInfo(filePath).fileName()));
    return true;
}

bool MainWindow::doLoadVector(const QString& filePath)
{
    QString err;
    auto data = GdalVectorLoader::load(filePath, &err);
    if (!data)
    {
        m_statusLabel->setText(tr("Failed to load vector: %1")
                                   .arg(err.isEmpty() ? QFileInfo(filePath).fileName() : err));
        return false;
    }

    // 先切页并清掉其他视图（保留 vector 页面数据）
    showPage(PageVector);

    // 接管所有权，在 viewer 引用期间保持存活
    m_currentVectorData = std::move(data);
    m_vectorViewer->loadData(m_currentVectorData.get());

    m_currentFilePath = filePath;
    setWindowTitle(QString("PicModelViewer - %1").arg(QFileInfo(filePath).fileName()));

    m_stats.kind = StatsSnapshot::Vector;
    m_stats.a = m_currentVectorData->displayedCount;
    m_stats.truncated = m_currentVectorData->truncated;
    m_stats.extra = m_currentVectorData->geomType;
    updateStatsLabels();

    m_modelInfoDock->showVectorInfo(*m_currentVectorData);
    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(tr("Loaded vector: %1").arg(QFileInfo(filePath).fileName()));
    return true;
}

// ===== File type helpers（统一委托 FormatRegistry）=====
QStringList MainWindow::imageExtensions()
{
    return FormatRegistry::importExtensions(FileCategory::Image);
}

bool MainWindow::isImageExt(const QString& ext)
{
    return FormatRegistry::isImage(ext);
}

bool MainWindow::isRasterExt(const QString& ext)
{
    return FormatRegistry::isRaster(ext);
}

bool MainWindow::isVectorExt(const QString& ext)
{
    return FormatRegistry::isVector(ext);
}

bool MainWindow::isModelExt(const QString& ext)
{
    return FormatRegistry::isModel(ext);
}

QStringList MainWindow::allSupportedExtensions()
{
    return FormatRegistry::allExtensions();
}

QString MainWindow::allSupportedFilter()
{
    return FormatRegistry::allSupportedFilter();
}

void MainWindow::takeScreenshot()
{
    QString filePath = QFileDialog::getSaveFileName(this,
        tr("Save Screenshot"), SettingsService::lastDirectory(QStringLiteral("screenshot")),
        tr("PNG Image (*.png);;JPEG Image (*.jpg);;BMP Image (*.bmp)"));

    if (filePath.isEmpty())
        return;

    const QImage image = m_osgWidget->grabFramebuffer();
    if (image.isNull() || !image.save(filePath))
    {
        QMessageBox::warning(this, tr("Error"), tr("Failed to save screenshot"));
        return;
    }

    SettingsService::setLastDirectory(QStringLiteral("screenshot"), QFileInfo(filePath).absolutePath());
    m_statusLabel->setText(tr("Screenshot saved: %1").arg(filePath));
}

void MainWindow::exportScene()
{
    osg::Node* root = m_osgWidget ? m_osgWidget->getModelRoot() : nullptr;
    if (!root && m_osgWidget)
        root = m_osgWidget->getSceneData();

    if (!root)
    {
        m_statusLabel->setText(tr("No model to export"));
        return;
    }

    // 默认文件名与目录：沿用上次导出目录，优先用当前文件主名
    const QString lastDir = SettingsService::lastDirectory(QStringLiteral("export"));
    const QString base = m_currentFilePath.isEmpty()
        ? QStringLiteral("scene")
        : QFileInfo(m_currentFilePath).completeBaseName();
    const QString defaultPath = QDir(lastDir).filePath(base + ".osgb");

    const QString filter = tr("OpenSceneGraph Binary (*.osgb);;OpenSceneGraph ASCII (*.osgt);;"
                              "OSG Native (*.osg);;Wavefront OBJ (*.obj);;All Files (*)");
    QString filePath = QFileDialog::getSaveFileName(this, tr("Export Scene"), defaultPath, filter);
    if (filePath.isEmpty())
        return;

    if (QFileInfo(filePath).suffix().isEmpty())
        filePath += QStringLiteral(".osgb");

    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = osgDB::writeNodeFile(*root, PathUtils::toLocal8Bit(filePath));
    QApplication::restoreOverrideCursor();

    if (!ok)
    {
        QMessageBox::warning(this, tr("Export Failed"),
            tr("Could not write scene to:\n%1").arg(filePath));
        return;
    }

    SettingsService::setLastDirectory(QStringLiteral("export"), QFileInfo(filePath).absolutePath());
    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(tr("Scene exported: %1").arg(QFileInfo(filePath).fileName()));
}

void MainWindow::batchConvert()
{
    BatchConvertDialog dialog(this);
    dialog.exec();
}

void MainWindow::updateRecentFiles()
{
    m_recentFilesMenu->clear();

    if (m_recentFiles.isEmpty())
    {
        QAction* emptyAction = m_recentFilesMenu->addAction(tr("No recent files"));
        emptyAction->setEnabled(false);
    }
    else
    {
        for (const QString& file : m_recentFiles)
        {
            QAction* action = m_recentFilesMenu->addAction(QFileInfo(file).fileName());
            action->setToolTip(file);
            action->setData(file);
            connect(action, &QAction::triggered, this, &MainWindow::openRecentFile);
        }
        m_recentFilesMenu->addSeparator();
    }

    m_recentFilesMenu->addAction(m_clearRecentAction);

    // Update welcome page recent files
    if (m_welcomeWidget)
        m_welcomeWidget->setRecentFiles(m_recentFiles);
}

void MainWindow::addToRecentFiles(const QString& filePath)
{
    m_recentFiles.removeAll(filePath);
    m_recentFiles.prepend(filePath);
    while (m_recentFiles.size() > MAX_RECENT_FILES)
    {
        m_recentFiles.removeLast();
    }
    updateRecentFiles();

    // 立即落盘：即使随后发生崩溃，也能保留最近文件记录
    SettingsService::setRecentFiles(m_recentFiles);
    SettingsService::setLastDirectory(QStringLiteral("open"), QFileInfo(filePath).absolutePath());
}

void MainWindow::clearRecentFiles()
{
    m_recentFiles.clear();
    updateRecentFiles();
    SettingsService::setRecentFiles(m_recentFiles);
}

void MainWindow::openRecentFile()
{
    QAction* action = qobject_cast<QAction*>(sender());
    if (action)
    {
        QString filePath = action->data().toString();
        if (!filePath.isEmpty())
        {
            loadModel(filePath);
        }
    }
}

QString MainWindow::firstDroppedFile(const QMimeData* mimeData)
{
    if (!mimeData || !mimeData->hasUrls())
        return QString();

    // 拖拽可能带着多个条目（含文件夹、快捷方式），只取第一个能打开的：
    // 直接拿 urls().first() 会在拖入无关文件时把无效路径交给加载器报错
    const QList<QUrl> urls = mimeData->urls();
    for (const QUrl& url : urls)
    {
        if (!url.isLocalFile())
            continue;
        const QString path = url.toLocalFile();
        if (!QFileInfo(path).isFile())
            continue;
        if (!FormatRegistry::isSupported(path))
            continue;
        return path;
    }
    return QString();
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    // 仅对本应用能打开的格式接受拖放：否则光标应保持禁止，
    // 而不是松手后才弹一个“加载失败”对话框
    if (firstDroppedFile(event->mimeData()).isEmpty())
        return;

    event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event)
{
    const QString filePath = firstDroppedFile(event->mimeData());
    if (filePath.isEmpty())
        return;

    event->acceptProposedAction();
    // loadModel 内部按 FormatRegistry 分发到模型/图片/栅格/矢量
    loadModel(filePath);
}
