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
#include <algorithm>
#include <cstring>

#include <osgDB/ReadFile>
#include <osgDB/WriteFile>
#include <osg/Image>
#include <osg/Node>
#include <osg/Group>

void MainWindow::openFile()
{
    // 多选：模型 / 矢量可一次选多个，图片/栅格只取第一张
    const QStringList paths = QFileDialog::getOpenFileNames(this,
        tr("Open Data"), SettingsService::lastDirectory(QStringLiteral("open")),
        allSupportedFilter());

    if (paths.isEmpty())
        return;

    SettingsService::setLastDirectory(QStringLiteral("open"),
                                      QFileInfo(paths.first()).absolutePath());
    openFiles(paths);
}

void MainWindow::importData()
{
    // 导入对话框只列出模型与矢量：图片/栅格没有“追加”语义
    const QStringList paths = QFileDialog::getOpenFileNames(this,
        tr("Import Data"), SettingsService::lastDirectory(QStringLiteral("open")),
        FormatRegistry::importableFilter());

    if (paths.isEmpty())
        return;

    SettingsService::setLastDirectory(QStringLiteral("open"),
                                      QFileInfo(paths.first()).absolutePath());
    importFiles(paths);
}

void MainWindow::closeModel()
{
    if (m_loading)
        return;

    m_undoStack->clear();
    resetLoadBatch();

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
    loadFiles(QStringList{ filePath }, /*append=*/false);
}

void MainWindow::openFiles(const QStringList& filePaths)
{
    loadFiles(filePaths, /*append=*/false);
}

void MainWindow::importFiles(const QStringList& filePaths)
{
    loadFiles(filePaths, /*append=*/true);
}

void MainWindow::loadFiles(const QStringList& filePaths, bool append)
{
    // 已有加载在跑：丢弃本次请求（导航按钮已禁用）
    if (m_loading)
    {
        m_silentLoad = false;
        return;
    }

    const QStringList paths = normalizeFiles(filePaths);
    if (paths.isEmpty())
        return;

    // 按类别分组：模型 / 矢量 / 图片+栅格
    QStringList models, vectors, pictures;
    for (const QString& path : paths)
    {
        switch (FormatRegistry::categoryOf(path))
        {
        case FileCategory::Vector: vectors  << path; break;
        case FileCategory::Raster:
        case FileCategory::Image:  pictures << path; break;
        case FileCategory::Model:
        case FileCategory::Unknown:
        default:                   models   << path; break;
        }
    }

    resetLoadBatch();
    m_batch.append   = append;
    m_batch.silent   = m_silentLoad;
    m_batch.navigate = !append;   // 导入不重扫目录、不记最近文件

    m_loading = true;
    m_pendingFilePath = paths.first();
    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(tr("Loading..."));
    m_prevFileAction->setEnabled(false);
    m_nextFileAction->setEnabled(false);

    if (append)
    {
        // 导入只支持模型 / 矢量：图片与栅格只能打开，直接忽略
        m_batch.skipped += pictures.size();

        // 按当前页决定追加到哪一类：矢量页 → 矢量，否则 → 模型
        const bool onVectorPage = m_stackWidget->currentIndex() == PageVector;
        if (onVectorPage && !vectors.isEmpty())
        {
            m_batch.skipped += models.size();   // 矢量页里没有模型的显示位置
            loadVectorBatch(vectors, true);
            return;
        }

        m_batch.skipped += vectors.size();
        if (models.isEmpty())
        {
            m_loading = false;
            m_pendingFilePath.clear();
            m_statusLabel->setText(tr("Nothing to import: only models and vectors can be imported"));
            m_silentLoad = false;
            resetLoadBatch();
            updateFileNavState();
            return;
        }

        loadModelBatch(models, true);
        return;
    }

    // ---- 打开：模型组 > 矢量组 > 图片/栅格第一张（一次只显示一类） ----
    if (!models.isEmpty())
    {
        m_batch.skipped += vectors.size() + pictures.size();
        loadModelBatch(models, false);
        return;
    }

    if (!vectors.isEmpty())
    {
        m_batch.skipped += pictures.size();
        loadVectorBatch(vectors, false);
        return;
    }

    // 只剩图片 / 栅格：只打开第一张
    m_batch.skipped += pictures.size() - 1;
    const QString first = pictures.first();

    if (FormatRegistry::isRaster(first))
    {
        // 栅格走后台线程，批次计数在 onRasterReady 里补全
        m_batch.active = true;
        m_batch.total  = 1;
        requestRasterLoad(first);
        return;
    }

    const bool ok = doLoadImage(first);
    m_batch.loaded      = ok ? 1 : 0;
    m_batch.failed      = ok ? 0 : 1;
    m_batch.primaryPath = ok ? first : QString();
    appendSkippedNotice();
    resetLoadBatch();
    finishLoad(ok ? first : QString());
}

void MainWindow::loadModelBatch(const QStringList& paths, bool append)
{
    // 导入到已有场景 = 追加；打开、或场景为空时仍走替换
    const bool appendToScene = append
        && m_stackWidget->currentIndex() == PageModel
        && m_osgWidget->getSceneData() != nullptr;

    m_batch.append = appendToScene;
    m_batch.total  = paths.size();
    m_batch.active = true;

    if (!appendToScene)
    {
        // 打开（或导入到空场景）：切到模型页并清掉其它视图的残留内容
        showPage(PageModel);
    }

    // 节点编辑器不能指向即将被替换的旧场景；场景树随 sceneChanged 重建
    m_nodeEditorDock->setNode(nullptr);
    if (!appendToScene)
        m_sceneTreeDock->clearTree();

    // AsyncModelLoader 内部串行排队，多文件按选择顺序逐个加载
    for (const QString& path : paths)
        m_asyncLoader->requestLoad(path);
}

void MainWindow::onModelLoadFinished(const ModelLoadResult& result)
{
    applyModelResult(result);
}

void MainWindow::applyModelResult(const ModelLoadResult& result)
{
    // 防御：没有批次上下文（例如实现变动导致的意外结果）按单文件处理
    if (!m_batch.active)
    {
        resetLoadBatch();
        m_batch.active = true;
        m_batch.total  = 1;
    }

    ++m_batch.finished;

    if (result.isValid())
    {
        ++m_batch.loaded;
        m_batch.vertexCount += result.info.vertexCount;
        m_batch.faceCount   += result.info.faceCount;
        m_batch.fileSize    += result.info.fileSize;

        if (m_batch.primaryPath.isEmpty())
        {
            m_batch.primaryPath = result.filePath;
            m_batch.primaryInfo = result.info;
        }

        // 第一个结果替换场景（打开语义），其余追加；导入时全部追加
        if (m_batch.sceneReady || m_batch.append)
            m_osgWidget->appendSceneData(result.node.get());
        else
            m_osgWidget->setSceneData(result.node.get());
        m_batch.sceneReady = true;
    }
    else
    {
        ++m_batch.failed;
        if (m_batch.firstError.isEmpty())
        {
            m_batch.firstError = result.error.isEmpty()
                ? tr("Failed to load: %1").arg(QFileInfo(result.filePath).fileName())
                : result.error;
        }
    }

    if (m_batch.finished >= m_batch.total)
        finishModelBatch();
}

void MainWindow::finishModelBatch()
{
    m_batch.active = false;

    if (m_batch.loaded == 0)
    {
        const QString msg = m_batch.firstError.isEmpty()
            ? tr("Failed to load %1 file(s)").arg(m_batch.failed)
            : m_batch.firstError;
        m_statusLabel->setStyleSheet("color: #ff6b6b; font-weight: bold;");
        m_statusLabel->setText(msg);

        if (!m_batch.silent)
            QMessageBox::warning(this, tr("Error"), msg);

        QTimer::singleShot(4000, this, [this]() { m_statusLabel->setStyleSheet(QString()); });

        resetLoadBatch();
        finishLoad(QString());
        return;
    }

    // 全部结果写入场景后再统一取景：连续追加时不会逐次重置相机
    m_osgWidget->fitToView();
    m_nodeEditorDock->setNode(nullptr);

    // 信息面板展示主文件的真实文件信息；状态栏统计展示整个场景的合计
    m_modelInfoDock->updateInfo(m_batch.primaryInfo);

    m_stats.kind = StatsSnapshot::Model;
    m_stats.a = m_batch.vertexCount;
    m_stats.b = m_batch.faceCount;
    m_stats.extra.clear();
    updateStatsLabels();

    m_currentFilePath = m_batch.primaryPath;
    setWindowTitle(QString("PicModelViewer - %1").arg(QFileInfo(m_batch.primaryPath).fileName()));

    showPage(PageModel);

    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(m_batch.loaded > 1
        ? tr("Loaded %1 models").arg(m_batch.loaded)
        : tr("Loaded: %1").arg(QFileInfo(m_batch.primaryPath).fileName()));
    if (m_batch.failed > 0)
        m_statusLabel->setText(m_statusLabel->text() + "  " + tr("(%1 failed)").arg(m_batch.failed));
    appendSkippedNotice();

    const bool navigate = m_batch.navigate;
    const QString primary = m_batch.primaryPath;
    resetLoadBatch();

    if (navigate)
    {
        finishLoad(primary);
    }
    else
    {
        m_loading = false;
        m_pendingFilePath.clear();
        m_silentLoad = false;
        updateFileNavState();
    }
}

void MainWindow::resetLoadBatch()
{
    m_batch = LoadBatch();
}

void MainWindow::appendSkippedNotice()
{
    if (m_batch.skipped <= 0 || !m_statusLabel)
        return;

    const QString suffix = tr("(%1 file(s) skipped)").arg(m_batch.skipped);
    const QString text = m_statusLabel->text();
    m_statusLabel->setText(text.isEmpty() ? suffix : QStringLiteral("%1  %2").arg(text, suffix));
}

QStringList MainWindow::normalizeFiles(const QStringList& filePaths)
{
    QStringList out;
    for (const QString& raw : filePaths)
    {
        if (raw.isEmpty())
            continue;
        const QString path = QFileInfo(raw).absoluteFilePath();
        if (out.contains(path))
            continue;
        out << path;
    }
    return out;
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

void MainWindow::requestRasterLoad(const QString& filePath)
{
    m_statusLabel->setText(tr("Loading: %1").arg(QFileInfo(filePath).fileName()));
    m_asyncGdalLoader->requestRaster(filePath);
}

void MainWindow::onRasterReady(const RasterLoadResult& result)
{
    // 不在批次中（加载被取消或窗口即将关闭）时丢弃迟到的结果
    if (!m_batch.active)
        return;

    ++m_batch.finished;
    if (result.isValid())
    {
        ++m_batch.loaded;
        m_batch.primaryPath = result.filePath;
        applyRasterResult(result);
    }
    else
    {
        ++m_batch.failed;
        m_statusLabel->setText(tr("Failed to load raster: %1")
                                   .arg(result.error.isEmpty()
                                            ? QFileInfo(result.filePath).fileName()
                                            : result.error));
    }

    appendSkippedNotice();
    resetLoadBatch();
    finishLoad(result.isValid() ? result.filePath : QString());
}

void MainWindow::applyRasterResult(const RasterLoadResult& result)
{
    const QString& filePath = result.filePath;
    const GdalRasterMeta& meta = result.meta;

    showPage(PageImage);

    m_imageViewer->loadImage(result.image.get(), filePath);
    m_currentFilePath = filePath;
    setWindowTitle(QString("PicModelViewer - %1").arg(QFileInfo(filePath).fileName()));

    m_stats.kind = StatsSnapshot::Raster;
    m_stats.a = meta.width;
    m_stats.b = meta.height;
    m_stats.c = meta.bandCount;
    m_stats.extra = meta.dataType;
    updateStatsLabels();

    m_modelInfoDock->showRasterInfo(filePath, meta, result.image.get());
    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(tr("Loaded raster: %1").arg(QFileInfo(filePath).fileName()));
}

void MainWindow::loadVectorBatch(const QStringList& paths, bool append)
{
    const bool appendToData = append
        && m_stackWidget->currentIndex() == PageVector
        && m_currentVectorData != nullptr;

    // VectorViewerWidget 只持有单个 GdalVectorData，多文件在 MainWindow 侧
    // 合并要素（GdalFeature::layerName 保留来源区分），不改 viewer 的数据模型
    m_vectorBatch.active    = true;
    m_vectorBatch.remaining = paths.size();
    m_vectorBatch.crsSeen.clear();
    m_vectorBatch.merged = appendToData
        ? std::make_unique<GdalVectorData>(*m_currentVectorData)
        : std::make_unique<GdalVectorData>();
    if (!m_vectorBatch.merged->crs.isEmpty())
        m_vectorBatch.crsSeen.insert(m_vectorBatch.merged->crs);

    // GDAL 在后台线程串行读取，结果逐个回到 onVectorReady
    for (const QString& path : paths)
        m_asyncGdalLoader->requestVector(path);
}

void MainWindow::onVectorReady(const VectorLoadResult& result)
{
    if (!m_vectorBatch.active || !m_vectorBatch.merged)
        return;   // 批次已结束（取消或重新打开），丢弃迟到的结果

    --m_vectorBatch.remaining;

    if (!result.isValid())
    {
        ++m_batch.failed;
        if (m_batch.firstError.isEmpty())
        {
            m_batch.firstError = result.error.isEmpty()
                ? tr("Failed to load vector: %1").arg(QFileInfo(result.filePath).fileName())
                : result.error;
        }
    }
    else
    {
        ++m_batch.loaded;
        if (m_batch.primaryPath.isEmpty())
            m_batch.primaryPath = result.data->filePath;

        if (!result.data->crs.isEmpty())
            m_vectorBatch.crsSeen.insert(result.data->crs);

        // 第一份直接接管（不做无谓的要素复制）
        if (m_vectorBatch.merged->filePath.isEmpty())
        {
            m_vectorBatch.merged = std::make_unique<GdalVectorData>(std::move(*result.data));
        }
        else
        {
            GdalVectorData& merged = *m_vectorBatch.merged;
            const GdalVectorData& one = *result.data;

            // 后续文件：合并包围盒与计数，不同几何类型标记为混合
            merged.minX = std::min(merged.minX, one.minX);
            merged.minY = std::min(merged.minY, one.minY);
            merged.maxX = std::max(merged.maxX, one.maxX);
            merged.maxY = std::max(merged.maxY, one.maxY);
            if (merged.geomType != one.geomType)
                merged.geomType = tr("Mixed");

            merged.features += one.features;
            merged.featureCount   += one.featureCount;
            merged.displayedCount += one.displayedCount;
            merged.truncated = merged.truncated || one.truncated;
            merged.layerCount += one.layerCount;
        }
    }

    if (m_vectorBatch.remaining > 0)
        return;

    finishVectorBatch();
}

void MainWindow::finishVectorBatch()
{
    std::unique_ptr<GdalVectorData> merged = std::move(m_vectorBatch.merged);
    const QSet<QString> crsSeen = m_vectorBatch.crsSeen;
    m_vectorBatch = VectorBatch();

    if (m_batch.loaded == 0)
    {
        m_loading = false;
        m_pendingFilePath.clear();

        const QString msg = m_batch.firstError.isEmpty()
            ? tr("Failed to load %1 file(s)").arg(m_batch.failed)
            : m_batch.firstError;
        m_statusLabel->setStyleSheet("color: #ff6b6b; font-weight: bold;");
        m_statusLabel->setText(msg);

        if (!m_batch.silent)
            QMessageBox::warning(this, tr("Error"), msg);

        QTimer::singleShot(4000, this, [this]() { m_statusLabel->setStyleSheet(QString()); });
        m_silentLoad = false;
        resetLoadBatch();
        updateFileNavState();
        return;
    }

    // 先切页并清掉其他视图（保留 vector 页面数据）
    showPage(PageVector);

    // 接管所有权，在 viewer 引用期间保持存活
    m_currentVectorData = std::move(merged);
    m_vectorViewer->loadData(m_currentVectorData.get());

    m_currentFilePath = m_currentVectorData->filePath;
    setWindowTitle(QString("PicModelViewer - %1").arg(QFileInfo(m_currentFilePath).fileName()));

    m_stats.kind = StatsSnapshot::Vector;
    m_stats.a = m_currentVectorData->displayedCount;
    m_stats.truncated = m_currentVectorData->truncated;
    m_stats.extra = m_currentVectorData->geomType;
    updateStatsLabels();

    m_modelInfoDock->showVectorInfo(*m_currentVectorData);
    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(m_batch.loaded > 1
        ? tr("Loaded %1 vector files").arg(m_batch.loaded)
        : tr("Loaded vector: %1").arg(QFileInfo(m_currentFilePath).fileName()));
    if (m_batch.failed > 0)
        m_statusLabel->setText(m_statusLabel->text() + "  " + tr("(%1 failed)").arg(m_batch.failed));
    if (crsSeen.size() > 1)
        m_statusLabel->setText(m_statusLabel->text() + "  "
            + tr("(different CRS, positions may be misaligned)"));
    appendSkippedNotice();

    const bool navigate = m_batch.navigate;
    const QString primary = m_batch.primaryPath.isEmpty() ? m_currentFilePath
                                                          : m_batch.primaryPath;
    resetLoadBatch();

    if (navigate)
        finishLoad(primary);
    else
    {
        m_loading = false;
        m_pendingFilePath.clear();
        m_silentLoad = false;
        updateFileNavState();
    }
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
            setThemedIcon(action, QStringLiteral(":/icons/file.svg"));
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
    const int limit = SettingsService::maxRecentFiles();
    if (limit <= 0)
        return;   // 用户在偏好设置里关闭了最近文件记录

    m_recentFiles.removeAll(filePath);
    m_recentFiles.prepend(filePath);
    while (m_recentFiles.size() > limit)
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

QStringList MainWindow::droppedFiles(const QMimeData* mimeData)
{
    QStringList out;
    if (!mimeData || !mimeData->hasUrls())
        return out;

    // 拖拽可能带着多个条目（含文件夹、快捷方式），只收集可打开的本地文件；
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
        out << path;
    }
    return out;
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    // 仅对本应用能打开的格式接受拖放：否则光标应保持禁止，
    // 而不是松手后才弹一个“加载失败”对话框
    if (droppedFiles(event->mimeData()).isEmpty())
        return;

    event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent* event)
{
    const QStringList paths = droppedFiles(event->mimeData());
    if (paths.isEmpty())
        return;

    event->acceptProposedAction();
    // 与“打开数据”一致：模型/矢量可多个，图片/栅格只取第一张
    openFiles(paths);
}
