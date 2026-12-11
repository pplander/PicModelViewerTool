// 信号连接、目录内导航与全屏切换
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
#include <cstring>

#include <osgDB/ReadFile>
#include <osgDB/WriteFile>
#include <osg/Image>
#include <osg/Node>
#include <osg/Group>

void MainWindow::setupConnections()
{
    // File
    connect(m_openAction, &QAction::triggered, this, &MainWindow::openFile);
    connect(m_closeAction, &QAction::triggered, this, &MainWindow::closeModel);
    connect(m_exitAction, &QAction::triggered, this, &QMainWindow::close);
    connect(m_clearRecentAction, &QAction::triggered, this, &MainWindow::clearRecentFiles);
    connect(m_prevFileAction, &QAction::triggered, this, &MainWindow::prevFile);
    connect(m_nextFileAction, &QAction::triggered, this, &MainWindow::nextFile);

    // View
    connect(m_resetViewAction, &QAction::triggered, m_osgWidget, &OSGWidget::resetCamera);
    connect(m_fitViewAction, &QAction::triggered, m_osgWidget, &OSGWidget::fitToView);
    connect(m_fullScreenAction, &QAction::triggered, this, &MainWindow::toggleFullScreen);

    // Display mode
    connect(m_solidAction, &QAction::triggered, [this]() { m_osgWidget->setDisplayMode(OSGWidget::Solid); });
    connect(m_wireframeAction, &QAction::triggered, [this]() { m_osgWidget->setDisplayMode(OSGWidget::Wireframe); });
    connect(m_pointsAction, &QAction::triggered, [this]() { m_osgWidget->setDisplayMode(OSGWidget::Points); });
    connect(m_solidWireframeAction, &QAction::triggered, [this]() { m_osgWidget->setDisplayMode(OSGWidget::SolidAndWireframe); });

    // Tools
    connect(m_screenshotAction, &QAction::triggered, this, &MainWindow::takeScreenshot);
    connect(m_exportSceneAction, &QAction::triggered, this, &MainWindow::exportScene);

    // 状态栏世界坐标：鼠标在模型表面移动时实时显示命中点
    connect(m_osgWidget, &OSGWidget::cursorWorldPosition, this,
            [this](const osg::Vec3& pos, bool valid) {
        if (!m_coordLabel) return;
        m_coordLabel->setText(valid
            ? QString("X: %1  Y: %2  Z: %3")
                  .arg(pos.x(), 0, 'f', 2)
                  .arg(pos.y(), 0, 'f', 2)
                  .arg(pos.z(), 0, 'f', 2)
            : tr("X: --  Y: --  Z: --"));
    });

    // Batch convert
    connect(m_batchConvertAction, &QAction::triggered, this, &MainWindow::batchConvert);

    // OSG Handlers - send correct ASCII key codes directly to OSG event queue
    connect(m_toggleStatsAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('s');  // StatsHandler default key
    });
    connect(m_toggleHelpAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('h');  // HelpHandler default key
    });
    connect(m_captureScreenAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('c');  // ScreenCaptureHandler default key
    });
    connect(m_cycleThreadingAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('m');  // ThreadingHandler default key
    });
    connect(m_increaseLODAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('*');  // LODScaleHandler increase key
    });
    connect(m_decreaseLODAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('/');  // LODScaleHandler decrease key
    });
    connect(m_toggleFullscreenAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('f');  // WindowSizeHandler fullscreen key
    });

    // Language
    connect(m_chineseAction, &QAction::triggered, [this]() {
        I18nManager::instance().setLanguage(I18nManager::Chinese);
    });
    connect(m_englishAction, &QAction::triggered, [this]() {
        I18nManager::instance().setLanguage(I18nManager::English);
    });
    connect(&I18nManager::instance(), &I18nManager::languageChanged, this, &MainWindow::retranslateUI);

    // Theme
    connect(m_themeGroup, &QActionGroup::triggered, [this](QAction* action) {
        Theme theme = static_cast<Theme>(action->data().toInt());
        setTheme(theme);
    });

    // Help
    connect(m_aboutAction, &QAction::triggered, this, &MainWindow::showAbout);

    // FPS
    connect(m_osgWidget, &OSGWidget::fpsChanged, [this](double fps) {
        m_fpsLabel->setText(QString("FPS: %1").arg(fps, 0, 'f', 1));
    });

    // Scene changed
    connect(m_osgWidget, &OSGWidget::sceneChanged, [this]() {
        if (m_osgWidget->getSceneData())
        {
            m_sceneTreeDock->updateTree(m_osgWidget->getSceneData());
        }
    });

    connect(m_asyncLoader, &AsyncModelLoader::loadStarted, this, [this](const QString& path) {
        m_statusLabel->setText(tr("Loading: %1").arg(QFileInfo(path).fileName()));
    });

    connect(m_asyncLoader, &AsyncModelLoader::loadResultReady,
            this, &MainWindow::onModelLoadFinished);

    connect(m_asyncLoader, &AsyncModelLoader::loadCancelled, this, [this]() {
        m_loading = false;
        m_pendingFilePath.clear();
        updateFileNavState();
    });

    // Scene tree selection -> highlight & info & editor
    connect(m_sceneTreeDock, &SceneTreeDock::nodeSelected, this, [this](osg::Node* node) {
        if (node)
        {
            m_osgWidget->selectNode(node);
            m_modelInfoDock->updateNodeInfo(node);
            m_nodeEditorDock->setNode(node);
        }
        else
        {
            m_osgWidget->clearSelection();
            m_modelInfoDock->updateNodeInfo(nullptr);
            m_nodeEditorDock->setNode(nullptr);
        }
    });

    // OSG 3D pick -> sync with tree & info & editor
    connect(m_osgWidget, &OSGWidget::nodeClicked, this, [this](osg::Node* node) {
        if (node)
        {
            m_sceneTreeDock->selectNode(node);
            m_modelInfoDock->updateNodeInfo(node);
            m_nodeEditorDock->setNode(node);
        }
        else
        {
            m_sceneTreeDock->selectNode(nullptr);
            m_modelInfoDock->updateNodeInfo(nullptr);
            m_nodeEditorDock->setNode(nullptr);
        }
    });

    // Node editor auto-wrap -> refresh scene tree and select wrapper
    connect(m_nodeEditorDock, &NodeEditorDock::nodeEdited, this, [this](osg::Node* node) {
        osg::Node* root = m_osgWidget->getSceneData();
        if (root)
            m_sceneTreeDock->updateTree(root);
        if (node)
        {
            m_sceneTreeDock->selectNode(node);
            m_modelInfoDock->updateNodeInfo(node);
        }
    });

    // Undo/redo may change scene graph structure -> refresh scene tree
    connect(m_undoStack, &QUndoStack::indexChanged, this, [this]() {
        osg::Node* root = m_osgWidget->getSceneData();
        if (root)
            m_sceneTreeDock->updateTree(root);

        // Check if current selected node is still in the scene graph
        osg::Node* selected = m_osgWidget->getSelectedNode();
        if (selected)
        {
            bool inScene = false;
            for (osg::Node* cur = selected; cur; )
            {
                if (cur == root) { inScene = true; break; }
                cur = (cur->getNumParents() > 0) ? cur->getParent(0) : nullptr;
            }
            if (!inScene)
            {
                m_osgWidget->clearSelection();
                m_modelInfoDock->updateNodeInfo(nullptr);
                m_nodeEditorDock->setNode(nullptr);
                m_sceneTreeDock->selectNode(nullptr);
            }
        }
    });

    // Welcome page
    connect(m_welcomeWidget, &WelcomeWidget::openClicked, this, &MainWindow::openFile);
    connect(m_welcomeWidget, &WelcomeWidget::convertClicked, this, &MainWindow::batchConvert);
    connect(m_welcomeWidget, &WelcomeWidget::recentFileClicked, this, &MainWindow::loadModel);
    // 文件拖到启动页上：与“打开文件”走同一条格式分发
    connect(m_welcomeWidget, &WelcomeWidget::fileDropped, this, &MainWindow::loadModel);

    // Vector viewer: show selected feature info in the info dock
    connect(m_vectorViewer, &VectorViewerWidget::featureSelected, this, [this](int index) {
        if (!m_currentVectorData) return;
        if (index < 0 || index >= m_currentVectorData->features.size())
        {
            m_modelInfoDock->updateNodeInfo(nullptr); // reuse selection-clear path
            return;
        }
        m_modelInfoDock->showVectorFeatureInfo(m_currentVectorData->features[index]);
        m_modelInfoDock->raise();
    });

    // Edit menu - node operations
    connect(m_deleteNodeAction, &QAction::triggered, this, [this]() {
        osg::Node* node = m_osgWidget->getSelectedNode();
        if (!node) return;
        // Find parent
        osg::Node* root = m_osgWidget->getSceneData();
        if (node == root)
        {
            QMessageBox::information(this, tr("Info"), tr("Cannot delete the root node."));
            return;
        }
        // Search for parent
        struct ParentFinder : public osg::NodeVisitor
        {
            osg::Node* target;
            osg::Group* parent = nullptr;
            ParentFinder(osg::Node* t) : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN), target(t) {}
            void apply(osg::Group& group) override
            {
                for (unsigned int i = 0; i < group.getNumChildren(); ++i)
                {
                    if (group.getChild(i) == target)
                    {
                        parent = &group;
                        return;
                    }
                }
                traverse(group);
            }
        } finder(node);
        if (root) root->accept(finder);
        if (finder.parent)
        {
            m_undoStack->push(new DeleteNodeCommand(finder.parent, node));
            m_osgWidget->clearSelection();
            m_nodeEditorDock->setNode(nullptr);
        }
    });

    connect(m_hideNodeAction, &QAction::triggered, this, [this]() {
        osg::Node* node = m_osgWidget->getSelectedNode();
        if (!node) return;
        bool visible = (node->getNodeMask() != 0);
        m_undoStack->push(new VisibilityCommand(node, !visible));
    });

    connect(m_duplicateNodeAction, &QAction::triggered, this, [this]() {
        osg::Node* node = m_osgWidget->getSelectedNode();
        if (!node) return;
        osg::Node* root = m_osgWidget->getSceneData();
        if (node == root) return;
        // Find parent and clone
        struct ParentFinder : public osg::NodeVisitor
        {
            osg::Node* target;
            osg::Group* parent = nullptr;
            ParentFinder(osg::Node* t) : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN), target(t) {}
            void apply(osg::Group& group) override
            {
                for (unsigned int i = 0; i < group.getNumChildren(); ++i)
                {
                    if (group.getChild(i) == target)
                    {
                        parent = &group;
                        return;
                    }
                }
                traverse(group);
            }
        } finder(node);
        if (root) root->accept(finder);
        if (finder.parent)
        {
            osg::ref_ptr<osg::Node> clone = dynamic_cast<osg::Node*>(node->clone(osg::CopyOp::DEEP_COPY_ALL));
            if (clone)
            {
                m_undoStack->push(new DuplicateNodeCommand(finder.parent, clone.get()));
            }
        }
    });
}

void MainWindow::toggleFullScreen()
{
    if (isFullScreen())
    {
        showNormal();
        m_fullScreenAction->setChecked(false);
    }
    else
    {
        showFullScreen();
        m_fullScreenAction->setChecked(true);
    }
}

void MainWindow::scanDirectoryFiles(const QString& filePath)
{
    QFileInfo fileInfo(filePath);
    QDir dir = fileInfo.absoluteDir();

    // Get all supported extensions (models + images + raster + vector)
    QStringList supportedExts = allSupportedExtensions();
    QStringList nameFilters;
    for (const QString& ext : supportedExts)
    {
        nameFilters << QString("*.%1").arg(ext.toLower());
    }

    // Scan directory for supported files
    m_dirFiles.clear();
    QStringList entries = dir.entryList(nameFilters, QDir::Files, QDir::Name | QDir::IgnoreCase);
    for (const QString& entry : entries)
    {
        m_dirFiles.append(dir.absoluteFilePath(entry));
    }

    // Find current file index
    QString absPath = fileInfo.absoluteFilePath();
    m_currentFileIndex = m_dirFiles.indexOf(absPath);

    updateFileNavState();
}

void MainWindow::prevFile()
{
    if (m_loading) return;
    if (m_dirFiles.isEmpty() || m_currentFileIndex <= 0)
        return;
    m_currentFileIndex--;
    m_silentLoad = true;
    loadModel(m_dirFiles[m_currentFileIndex]);
}

void MainWindow::nextFile()
{
    if (m_loading) return;
    if (m_dirFiles.isEmpty() || m_currentFileIndex >= m_dirFiles.size() - 1)
        return;
    m_currentFileIndex++;
    m_silentLoad = true;
    loadModel(m_dirFiles[m_currentFileIndex]);
}

void MainWindow::updateFileNavState()
{
    bool hasPrev = m_currentFileIndex > 0;
    bool hasNext = m_currentFileIndex >= 0 && m_currentFileIndex < m_dirFiles.size() - 1;

    m_prevFileAction->setEnabled(hasPrev);
    m_nextFileAction->setEnabled(hasNext);

    if (m_currentFileIndex >= 0 && !m_dirFiles.isEmpty())
    {
        m_fileIndexLabel->setText(tr("%1 / %2").arg(m_currentFileIndex + 1).arg(m_dirFiles.size()));
    }
    else
    {
        m_fileIndexLabel->setText("");
    }
}
