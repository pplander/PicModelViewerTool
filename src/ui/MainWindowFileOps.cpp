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
#include "converter/ModelConverter.h"
#include "core/FormatRegistry.h"
#include "core/I18nManager.h"
#include "core/Logger.h"
#include "core/PathUtils.h"
#include "core/SettingsService.h"
#include "ui/WelcomeWidget.h"
#include "ui/BatchConvertDialog.h"
#include "ui/RenderImageDialog.h"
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
#include <osg/Image>
#include <osg/Node>
#include <osg/Group>

void MainWindow::openFile()
{
    // 多选：模型 / 矢量可一次选多个，图片/栅格只取第一张
    const QStringList paths = QFileDialog::getOpenFileNames(this,
        tr("Open Data"), SettingsService::lastDirectory(QStringLiteral("open")),
        FormatRegistry::allSupportedFilter());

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
    LoadCoordinator::Options loadOptions;
    loadOptions.append   = append;
    loadOptions.silent   = m_silentLoad;
    loadOptions.navigate = !append;   // 导入不重扫目录、不记最近文件
    m_load.begin(loadOptions);

    m_loading = true;
    m_pendingFilePath = paths.first();
    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(tr("Loading..."));
    m_prevFileAction->setEnabled(false);
    m_nextFileAction->setEnabled(false);

    if (append)
    {
        // 导入只支持模型 / 矢量：图片与栅格只能打开，直接忽略
        m_load.noteSkipped(pictures.size());

        // 按当前页决定追加到哪一类：矢量页 → 矢量，否则 → 模型
        const bool onVectorPage = m_stackWidget->currentIndex() == PageVector;
        if (onVectorPage && !vectors.isEmpty())
        {
            m_load.noteSkipped(models.size());   // 矢量页里没有模型的显示位置
            loadVectorBatch(vectors, true);
            return;
        }

        m_load.noteSkipped(vectors.size());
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
        m_load.noteSkipped(vectors.size() + pictures.size());
        loadModelBatch(models, false);
        return;
    }

    if (!vectors.isEmpty())
    {
        m_load.noteSkipped(pictures.size());
        loadVectorBatch(vectors, false);
        return;
    }

    // 只剩图片 / 栅格：只打开第一张
    m_load.noteSkipped(pictures.size() - 1);
    const QString first = pictures.first();

    if (FormatRegistry::isRaster(first))
    {
        // 栅格走后台线程，批次计数在 onRasterReady 里补全
        m_load.setTotal(1);
        requestRasterLoad(first);
        return;
    }

    const bool ok = doLoadImage(first);
    m_load.recordRasterResult(ok, ok ? first : QString(), QString());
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

    m_load.setTotal(paths.size());
    m_load.setAppend(appendToScene);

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
    // 该结果是否替换场景（第一个结果替换，其余追加；导入时全部追加）
    const bool replaceScene = m_load.recordModelResult(result);

    if (result.isValid())
    {
        if (replaceScene)
            m_osgWidget->setSceneData(result.node.get());
        else
            m_osgWidget->appendSceneData(result.node.get());
        m_load.markSceneReady();
    }

    if (m_load.allResultsArrived())
        finishModelBatch();
}

void MainWindow::finishModelBatch()
{
    m_load.markFinished();

    const LoadCoordinator::Options options = m_load.options();

    if (m_load.loaded() == 0)
    {
        const QString msg = m_load.firstError().isEmpty()
            ? tr("Failed to load %1 file(s)").arg(m_load.failed())
            : m_load.firstError();
        m_statusLabel->setStyleSheet("color: #ff6b6b; font-weight: bold;");
        m_statusLabel->setText(msg);

        if (!options.silent)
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
    m_modelInfoDock->updateInfo(m_load.primaryInfo());

    m_stats.kind = StatsSnapshot::Model;
    m_stats.a = m_load.vertexCount();
    m_stats.b = m_load.faceCount();
    m_stats.extra.clear();
    updateStatsLabels();

    m_currentFilePath = m_load.primaryPath();
    setWindowTitle(QString("PicModelViewer - %1").arg(QFileInfo(m_load.primaryPath()).fileName()));

    showPage(PageModel);

    m_statusLabel->setStyleSheet(QString());
    m_statusLabel->setText(m_load.loaded() > 1
        ? tr("Loaded %1 models").arg(m_load.loaded())
        : tr("Loaded: %1").arg(QFileInfo(m_load.primaryPath()).fileName()));
    if (m_load.failed() > 0)
        m_statusLabel->setText(m_statusLabel->text() + "  " + tr("(%1 failed)").arg(m_load.failed()));
    appendSkippedNotice();

    const bool navigate = options.navigate;
    const QString primary = m_load.primaryPath();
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
    m_load.reset();
}

void MainWindow::appendSkippedNotice()
{
    if (m_load.skipped() <= 0 || !m_statusLabel)
        return;

    const QString suffix = tr("(%1 file(s) skipped)").arg(m_load.skipped());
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
    if (!m_load.isActive())
        return;

    if (result.isValid())
    {
        m_load.recordRasterResult(true, result.filePath, QString());
        applyRasterResult(result);
    }
    else
    {
        m_load.recordRasterResult(false, result.filePath,
            result.error.isEmpty()
                ? tr("Failed to load raster: %1").arg(QFileInfo(result.filePath).fileName())
                : result.error);
        m_statusLabel->setText(m_load.firstError());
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
        m_load.recordVectorResult(false, result.filePath,
            result.error.isEmpty()
                ? tr("Failed to load vector: %1").arg(QFileInfo(result.filePath).fileName())
                : result.error);
    }
    else
    {
        m_load.recordVectorResult(true, result.data->filePath, QString());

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

    if (m_load.loaded() == 0)
    {
        m_loading = false;
        m_pendingFilePath.clear();

        const QString msg = m_load.firstError().isEmpty()
            ? tr("Failed to load %1 file(s)").arg(m_load.failed())
            : m_load.firstError();
        m_statusLabel->setStyleSheet("color: #ff6b6b; font-weight: bold;");
        m_statusLabel->setText(msg);

        if (!m_load.options().silent)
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
    m_statusLabel->setText(m_load.loaded() > 1
        ? tr("Loaded %1 vector files").arg(m_load.loaded())
        : tr("Loaded vector: %1").arg(QFileInfo(m_currentFilePath).fileName()));
    if (m_load.failed() > 0)
        m_statusLabel->setText(m_statusLabel->text() + "  " + tr("(%1 failed)").arg(m_load.failed()));
    if (crsSeen.size() > 1)
        m_statusLabel->setText(m_statusLabel->text() + "  "
            + tr("(different CRS, positions may be misaligned)"));
    appendSkippedNotice();

    const bool navigate = m_load.options().navigate;
    const QString primary = m_load.primaryPath().isEmpty() ? m_currentFilePath
                                                           : m_load.primaryPath();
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

void MainWindow::renderSceneImage()
{
    if (!m_osgWidget || !m_osgWidget->getSceneData())
    {
        m_statusLabel->setText(tr("No model to render"));
        return;
    }

    RenderImageDialog dialog(this);

    // 默认文件名沿用当前文件主名，目录取上次出图目录
    const QString lastDir = SettingsService::lastDirectory(QStringLiteral("renderImage"));
    const QString base = m_currentFilePath.isEmpty()
        ? QStringLiteral("scene")
        : QFileInfo(m_currentFilePath).completeBaseName();
    dialog.setFilePath(QDir(lastDir).filePath(base + QStringLiteral(".png")));

    if (dialog.exec() != QDialog::Accepted)
        return;

    const QString filePath = dialog.filePath().trimmed();
    if (filePath.isEmpty())
    {
        QMessageBox::warning(this, tr("Render Image"), tr("Please choose an output file"));
        return;
    }

    osg::Vec4 clearColor(1.0f, 1.0f, 1.0f, 1.0f);
    switch (dialog.backgroundMode())
    {
    case RenderImageDialog::TransparentBackground:
        clearColor.set(0.0f, 0.0f, 0.0f, 0.0f);   // alpha=0：PNG 输出透明背景
        break;
    case RenderImageDialog::CurrentBackground:
        clearColor = m_osgWidget->backgroundColor();
        break;
    case RenderImageDialog::WhiteBackground:
    default:
        break;
    }

    // 超采样：先按 N 倍尺寸渲染，再平滑缩到目标尺寸，边缘更干净
    const int scale = qMax(1, dialog.supersampleFactor());
    const int targetWidth = dialog.imageWidth();
    const int targetHeight = dialog.imageHeight();

    QApplication::setOverrideCursor(Qt::WaitCursor);
    osg::Image* rawImage = nullptr;
    const bool rendered = m_osgWidget->renderToImage(
        targetWidth * scale, targetHeight * scale, clearColor, &rawImage);
    QApplication::restoreOverrideCursor();

    osg::ref_ptr<osg::Image> renderedImage = rawImage;   // 接管所有权
    QImage image;
    if (rendered && renderedImage.valid() && renderedImage->data()
        && renderedImage->getPixelFormat() == GL_RGBA
        && renderedImage->getDataType() == GL_UNSIGNED_BYTE)
    {
        // osg::Image 原点在左下（BOTTOM_LEFT），与 Qt 相反，需要垂直翻转；
        // mirrored() 返回深拷贝，之后释放 osg::Image 也安全
        const QImage view(renderedImage->data(),
                          renderedImage->s(), renderedImage->t(),
                          renderedImage->getRowSizeInBytes(),
                          QImage::Format_RGBA8888);
        image = view.mirrored(false, true);
        if (scale > 1)
        {
            image = image.scaled(targetWidth, targetHeight,
                                 Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        }
    }

    if (image.isNull())
    {
        QMessageBox::warning(this, tr("Render Image"),
                             tr("Failed to render the scene image"));
        return;
    }

    if (!image.save(filePath))
    {
        QMessageBox::warning(this, tr("Error"),
                             tr("Failed to save image: %1").arg(filePath));
        return;
    }

    SettingsService::setLastDirectory(QStringLiteral("renderImage"), QFileInfo(filePath).absolutePath());
    m_statusLabel->setText(tr("Image rendered: %1 (%2 x %3)")
                               .arg(QFileInfo(filePath).fileName())
                               .arg(targetWidth)
                               .arg(targetHeight));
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

    // 可选格式按运行时能力生成：OSG 已安装插件 + Assimp 实际导出器
    const QString filter = ModelConverter::sceneExportFilter();
    QString filePath = QFileDialog::getSaveFileName(this, tr("Export Scene"), defaultPath, filter);
    if (filePath.isEmpty())
        return;

    if (QFileInfo(filePath).suffix().isEmpty())
        filePath += QStringLiteral(".osgb");

    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QString error = ModelConverter::exportNode(root, filePath);
    QApplication::restoreOverrideCursor();

    if (!error.isEmpty())
    {
        QMessageBox::warning(this, tr("Export Failed"), error);
        return;
    }

    SettingsService::setLastDirectory(QStringLiteral("export"), QFileInfo(filePath).absolutePath());
    m_statusLabel->setStyleSheet(QString());

    QString text = tr("Scene exported: %1").arg(QFileInfo(filePath).fileName());
    // Assimp 后端要先落 .obj 中继，纹理不会跟着走，明确告知避免被当成导出缺陷
    if (!ModelConverter::isOSGExportFormat(QFileInfo(filePath).suffix().toLower()))
        text += "  " + tr("(mesh only, textures not included)");
    m_statusLabel->setText(text);
}

void MainWindow::batchConvert()
{
    BatchConvertDialog dialog(this);
    dialog.exec();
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
