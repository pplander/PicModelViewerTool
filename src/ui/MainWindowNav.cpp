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
#include <QSignalBlocker>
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
    connect(m_importAction, &QAction::triggered, this, &MainWindow::importData);
    connect(m_closeAction, &QAction::triggered, this, &MainWindow::closeModel);
    connect(m_exitAction, &QAction::triggered, this, &QMainWindow::close);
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

    // OSG Handlers - send correct ASCII key codes directly to OSG event queue.
    // 按键本身由 OSGWidget 转发（见 OSGWidget::keyPressEvent），这里只是给
    // 菜单点击提供同一个入口，两者不会再重复响应同一次敲键。
    connect(m_toggleStatsAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('s');  // StatsHandler: 开关统计面板
    });
    connect(m_toggleHelpAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('h');  // HelpHandler
    });
    connect(m_captureScreenAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('c');  // ScreenCaptureHandler
    });
    connect(m_cycleThreadingAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('m');  // ThreadingHandler
    });
    connect(m_increaseLODAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('*');  // LODScaleHandler 增大
    });
    connect(m_decreaseLODAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('/');  // LODScaleHandler 减小
    });
    connect(m_recordCameraPathAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('z');  // RecordCameraPathHandler 录制
    });
    connect(m_playCameraPathAction, &QAction::triggered, [this]() {
        m_osgWidget->sendOSGKeyEvent('Z');  // RecordCameraPathHandler 回放
    });

    // 3D 视图内的键盘操作：窗口级动作交回主窗口执行。
    // Esc 曾经直连 QMainWindow::close：模型加载后焦点在 3D 视图，误按一下就会
    // 退出整个程序。现在 Esc 只用于退出全屏，不再关窗口（退出走 File → Exit / Ctrl+Q）。
    connect(m_osgWidget, &OSGWidget::exitRequested, this, [this]() {
        if (isFullScreen())
            toggleFullScreen();
    });
    connect(m_osgWidget, &OSGWidget::fullScreenToggleRequested, this, &MainWindow::toggleFullScreen);
    connect(m_osgWidget, &OSGWidget::windowSizeScaleRequested, this, &MainWindow::scaleWindowSize);

    // 显示模式：键盘 W 循环与菜单共用同一状态，用信号回写勾选
    connect(m_osgWidget, &OSGWidget::displayModeChanged, this,
            [this](OSGWidget::DisplayMode mode) {
        QAction* action = nullptr;
        switch (mode)
        {
        case OSGWidget::Wireframe:       action = m_wireframeAction;      break;
        case OSGWidget::Points:          action = m_pointsAction;         break;
        case OSGWidget::SolidAndWireframe: action = m_solidWireframeAction; break;
        case OSGWidget::Solid:
        default:                         action = m_solidAction;          break;
        }
        if (!action) return;
        // 注意：不能只对目标 action 用 QSignalBlocker —— QActionGroup 的排他性
        // 靠各个 action 的 toggled 信号维护，被阻断后会出现两项同时勾选。
        // 这里显式遍历整组，只勾选目标项。
        for (QAction* candidate : m_displayModeGroup->actions())
        {
            const QSignalBlocker blocker(candidate);
            candidate->setChecked(candidate == action);
        }
    });

    connect(m_cycleDisplayModeAction, &QAction::triggered, m_osgWidget, &OSGWidget::cycleDisplayMode);

    // 标准视图：菜单项按 data() 对应方位，切换后由信号回写勾选
    connect(m_standardViewGroup, &QActionGroup::triggered, this, [this](QAction* action) {
        if (!action)
            return;
        m_osgWidget->setStandardView(
            static_cast<OSGWidget::StandardView>(action->data().toInt()));
    });
    connect(m_osgWidget, &OSGWidget::standardViewChanged, this,
            [this](OSGWidget::StandardView view) {
        for (QAction* candidate : m_standardViewGroup->actions())
        {
            const QSignalBlocker blocker(candidate);
            candidate->setChecked(candidate->data().toInt() == static_cast<int>(view));
        }
    });

    // 正交投影：菜单项 ↔ 控件状态双向同步
    connect(m_orthographicAction, &QAction::toggled,
            m_osgWidget, &OSGWidget::setOrthographicProjection);
    connect(m_osgWidget, &OSGWidget::orthographicChanged, this, [this](bool enabled) {
        const QSignalBlocker blocker(m_orthographicAction);
        m_orthographicAction->setChecked(enabled);
    });

    // 测量：再次点击当前项即取消勾选（退出测量）；勾选表示进入该模式
    connect(m_measureGroup, &QActionGroup::triggered, this, [this](QAction* action) {
        if (!action)
            return;
        const auto mode = static_cast<OSGWidget::MeasureMode>(action->data().toInt());
        m_osgWidget->setMeasureMode(action->isChecked() ? mode : OSGWidget::NoMeasure);
    });
    connect(m_clearMeasureAction, &QAction::triggered, m_osgWidget, &OSGWidget::clearMeasurements);
    // 显式退出测量：菜单/工具栏下拉与 Esc 走同一条路径，鼠标随之恢复巡航
    connect(m_exitMeasureAction, &QAction::triggered,
            [this]() { m_osgWidget->setMeasureMode(OSGWidget::NoMeasure); });
    connect(m_osgWidget, &OSGWidget::measureModeChanged, this, [this](OSGWidget::MeasureMode mode) {
        // Esc 退出或模式互斥都靠这里统一回写勾选
        for (QAction* candidate : m_measureGroup->actions())
        {
            const QSignalBlocker blocker(candidate);
            candidate->setChecked(candidate->data().toInt() == static_cast<int>(mode));
        }
        m_exitMeasureAction->setEnabled(mode != OSGWidget::NoMeasure);
    });

    connect(m_renderImageAction, &QAction::triggered, this, &MainWindow::renderSceneImage);

    // 相机操纵器：菜单与数字键 1-4 共用同一套切换逻辑
    connect(m_trackballManipulatorAction, &QAction::triggered, [this]() {
        m_osgWidget->setManipulatorType(OSGWidget::Trackball); });
    connect(m_flightManipulatorAction, &QAction::triggered, [this]() {
        m_osgWidget->setManipulatorType(OSGWidget::Flight); });
    connect(m_driveManipulatorAction, &QAction::triggered, [this]() {
        m_osgWidget->setManipulatorType(OSGWidget::Drive); });
    connect(m_terrainManipulatorAction, &QAction::triggered, [this]() {
        m_osgWidget->setManipulatorType(OSGWidget::Terrain); });

    connect(m_osgWidget, &OSGWidget::manipulatorChanged, this,
            [this](OSGWidget::ManipulatorType type) {
        QAction* action = nullptr;
        switch (type)
        {
        case OSGWidget::Flight:  action = m_flightManipulatorAction;  break;
        case OSGWidget::Drive:   action = m_driveManipulatorAction;   break;
        case OSGWidget::Terrain: action = m_terrainManipulatorAction; break;
        case OSGWidget::Trackball:
        default:                 action = m_trackballManipulatorAction; break;
        }
        if (!action) return;
        // 同 displayModeChanged：QActionGroup 的排他性依赖 toggled 信号，
        // 必须显式取消其余项，否则会出现两个操纵器同时勾选。
        for (QAction* candidate : m_manipulatorGroup->actions())
        {
            const QSignalBlocker blocker(candidate);
            candidate->setChecked(candidate == action);
        }
    });

    // 渲染开关：菜单项由 RenderOptionsBinder 创建并双向绑定（见 setupMenuBar），
    // 这里只补它与节点编辑器 Scene 页签的联动
    connect(m_osgWidget, &OSGWidget::lightEnabledChanged, m_nodeEditorDock, [this](bool) {
        // 节点编辑器的 Scene 页签里也有同一个开关，需要跟着改
        m_nodeEditorDock->syncSceneOptions();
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

    // Preferences
    connect(m_preferencesAction, &QAction::triggered, this, &MainWindow::showPreferences);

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
        resetLoadBatch();   // 取消后批次结果不会再到达，必须清掉计数
        updateFileNavState();
    });

    connect(m_asyncGdalLoader, &AsyncGdalLoader::rasterReady,
            this, &MainWindow::onRasterReady);
    connect(m_asyncGdalLoader, &AsyncGdalLoader::vectorReady,
            this, &MainWindow::onVectorReady);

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

    // Scene tree eye button -> 可见性切换同样进撤销栈；提交后 indexChanged
    // 会重建场景树并刷新小眼睛图标，并 requestRender 让画面立即变化。
    // 点被父级遮住的子节点时 ancestorsToShow 非空：先把隐藏的祖先打开，
    // 再显示节点本身，整组打包成一个撤销宏（一次 Ctrl+Z 全部回退）。
    connect(m_sceneTreeDock, &SceneTreeDock::nodeVisibilityToggled, this,
            [this](osg::Node* node, bool visible, const QList<osg::Node*>& ancestorsToShow) {
        if (!node) return;

        if (!visible)
        {
            m_undoStack->push(new VisibilityCommand(node, false));
            return;
        }

        // 收集真正需要打开的节点（先祖先后自身）；已经可见的跳过，
        // 否则会压入无效果的空命令 / 空宏，砸撤销历史
        QList<osg::Node*> toShow;
        for (osg::Node* ancestor : ancestorsToShow)
        {
            if (ancestor && ancestor->getNodeMask() == 0)
                toShow.append(ancestor);
        }
        if (node->getNodeMask() == 0)
            toShow.append(node);
        if (toShow.isEmpty()) return;

        if (toShow.size() == 1)
        {
            m_undoStack->push(new VisibilityCommand(toShow.first(), true));
            return;
        }

        m_undoStack->beginMacro(tr("Show Node"));
        for (osg::Node* target : toShow)
            m_undoStack->push(new VisibilityCommand(target, true));
        m_undoStack->endMacro();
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
        // 撤销/重做会换回另一份 drawable，画面必须重画（静止后渲染循环已停）
        m_osgWidget->requestRender();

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

void MainWindow::scaleWindowSize(bool enlarge)
{
    // 3D 视图里的 '>' / '<'：嵌入式 GL 窗口无法自己改尺寸，osgViewer 自带的
    // WindowSizeHandler 在这里是空实现，因此改由主窗口按 10% 步长缩放，
    // 并围绕当前中心位置伸缩（避免窗口跳走）。
    if (isFullScreen())
        return;

    const double factor = enlarge ? 1.1 : 1.0 / 1.1;
    QSize next(qRound(width() * factor), qRound(height() * factor));
    next = next.expandedTo(QSize(880, 560));   // 不低于主窗口最小尺寸

    const QRect frame = frameGeometry();
    QPoint topLeft = frame.center() - QPoint(next.width() / 2, next.height() / 2);
    if (const QScreen* current = screen())
    {
        const QRect avail = current->availableGeometry();
        const int maxX = qMax(avail.left(), avail.right() - next.width() + 1);
        const int maxY = qMax(avail.top(), avail.bottom() - next.height() + 1);
        topLeft.setX(qBound(avail.left(), topLeft.x(), maxX));
        topLeft.setY(qBound(avail.top(), topLeft.y(), maxY));
    }
    setGeometry(QRect(topLeft, next));
}

void MainWindow::scanDirectoryFiles(const QString& filePath)
{
    QFileInfo fileInfo(filePath);
    QDir dir = fileInfo.absoluteDir();

    // Get all supported extensions (models + images + raster + vector)
    QStringList supportedExts = FormatRegistry::allExtensions();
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
