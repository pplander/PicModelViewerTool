// 菜单栏、工具栏、语言切换与文字重译
// 由 MainWindow.cpp 按职责拆分（纯成员函数搬迁，无逻辑改动）

#include "ui/MainWindow.h"
#include "render/OSGWidget.h"
#include "loader/ModelLoader.h"
#include "loader/AsyncModelLoader.h"
#include "ui/ModelInfoDock.h"
#include "ui/SceneTreeDock.h"
#include "ui/NodeEditorDock.h"
#include "ui/PreProcessDock.h"
#include "ui/PostProcessDock.h"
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

void MainWindow::setupMenuBar()
{
    // File menu
    m_fileMenu = menuBar()->addMenu(tr("&File"));

    m_openAction = new QAction(tr("&Open Data..."), this);
    setThemedIcon(m_openAction, QStringLiteral(":/icons/open.svg"));
    m_openAction->setShortcut(QKeySequence::Open);
    m_openAction->setStatusTip(tr("Open one or more data files (models, vectors or images)"));
    m_fileMenu->addAction(m_openAction);

    m_importAction = new QAction(tr("&Import Data..."), this);
    setThemedIcon(m_importAction, QStringLiteral(":/icons/import.svg"));
    m_importAction->setShortcut(QKeySequence("Ctrl+I"));
    m_importAction->setStatusTip(tr("Append models or vectors to the current view (images cannot be imported)"));
    m_fileMenu->addAction(m_importAction);

    m_recentFilesMenu = m_fileMenu->addMenu(tr("&Recent Files"));
    setThemedIcon(m_recentFilesMenu, QStringLiteral(":/icons/recent.svg"));
    m_clearRecentAction = new QAction(tr("Clear Recent"), this);
    setThemedIcon(m_clearRecentAction, QStringLiteral(":/icons/clear-recent.svg"));
    m_recentFilesMenu->addAction(m_clearRecentAction);

    m_fileMenu->addSeparator();

    m_prevFileAction = new QAction(tr("Previous File"), this);
    setThemedIcon(m_prevFileAction, QStringLiteral(":/icons/prev.svg"));
    m_prevFileAction->setShortcut(QKeySequence("Alt+Left"));
    m_prevFileAction->setStatusTip(tr("Open previous model file in directory"));
    m_prevFileAction->setEnabled(false);
    m_prevFileAction->setAutoRepeat(false);
    m_fileMenu->addAction(m_prevFileAction);

    m_nextFileAction = new QAction(tr("Next File"), this);
    setThemedIcon(m_nextFileAction, QStringLiteral(":/icons/next.svg"));
    m_nextFileAction->setShortcut(QKeySequence("Alt+Right"));
    m_nextFileAction->setStatusTip(tr("Open next model file in directory"));
    m_nextFileAction->setEnabled(false);
    m_nextFileAction->setAutoRepeat(false);
    m_fileMenu->addAction(m_nextFileAction);

    m_fileMenu->addSeparator();

    m_closeAction = new QAction(tr("&Close"), this);
    setThemedIcon(m_closeAction, QStringLiteral(":/icons/close.svg"));
    m_closeAction->setShortcut(QKeySequence::Close);
    m_closeAction->setStatusTip(tr("Close current model"));
    m_fileMenu->addAction(m_closeAction);

    m_exportSceneAction = new QAction(tr("&Export Scene..."), this);
    setThemedIcon(m_exportSceneAction, QStringLiteral(":/icons/export.svg"));
    m_exportSceneAction->setShortcut(QKeySequence("Ctrl+E"));
    m_exportSceneAction->setStatusTip(tr("Export the current scene to a file"));
    m_fileMenu->addAction(m_exportSceneAction);

    m_fileMenu->addSeparator();

    m_exitAction = new QAction(tr("E&xit"), this);
    setThemedIcon(m_exitAction, QStringLiteral(":/icons/exit.svg"));
    m_exitAction->setShortcut(QKeySequence::Quit);
    m_exitAction->setStatusTip(tr("Exit application"));
    m_fileMenu->addAction(m_exitAction);

    // Edit menu
    m_editMenu = menuBar()->addMenu(tr("&Edit"));

    m_undoStack = new QUndoStack(this);
    // 简化/材质/纹理类命令保存的是整份快照，不限步数会随操作次数线性涨内存；
    // 上限取用户设置（默认 100），改动后由 Preferences 立即生效
    m_undoStack->setUndoLimit(SettingsService::undoLimit());
    m_undoAction = m_undoStack->createUndoAction(this, tr("&Undo"));
    m_undoAction->setShortcut(QKeySequence::Undo);
    m_undoAction->setStatusTip(tr("Undo last edit"));
    setThemedIcon(m_undoAction, QStringLiteral(":/icons/undo.svg"));
    m_editMenu->addAction(m_undoAction);

    m_redoAction = m_undoStack->createRedoAction(this, tr("&Redo"));
    m_redoAction->setShortcut(QKeySequence::Redo);
    m_redoAction->setStatusTip(tr("Redo last undone edit"));
    setThemedIcon(m_redoAction, QStringLiteral(":/icons/redo.svg"));
    m_editMenu->addAction(m_redoAction);

    m_editMenu->addSeparator();

    m_deleteNodeAction = new QAction(tr("Delete Node"), this);
    setThemedIcon(m_deleteNodeAction, QStringLiteral(":/icons/delete-node.svg"));
    m_deleteNodeAction->setShortcut(QKeySequence::Delete);
    m_deleteNodeAction->setStatusTip(tr("Delete selected node from scene"));
    m_editMenu->addAction(m_deleteNodeAction);

    m_hideNodeAction = new QAction(tr("Hide/Show Node"), this);
    setThemedIcon(m_hideNodeAction, QStringLiteral(":/icons/hide-node.svg"));
    m_hideNodeAction->setShortcut(QKeySequence("Ctrl+H"));
    m_hideNodeAction->setStatusTip(tr("Toggle visibility of selected node"));
    m_editMenu->addAction(m_hideNodeAction);

    m_duplicateNodeAction = new QAction(tr("Duplicate Node"), this);
    setThemedIcon(m_duplicateNodeAction, QStringLiteral(":/icons/duplicate-node.svg"));
    m_duplicateNodeAction->setShortcut(QKeySequence("Ctrl+D"));
    m_duplicateNodeAction->setStatusTip(tr("Duplicate selected node"));
    m_editMenu->addAction(m_duplicateNodeAction);

    // View menu
    m_viewMenu = menuBar()->addMenu(tr("&View"));

    m_resetViewAction = new QAction(tr("Reset View"), this);
    setThemedIcon(m_resetViewAction, QStringLiteral(":/icons/home.svg"));
    m_resetViewAction->setShortcut(QKeySequence("Home"));
    m_resetViewAction->setStatusTip(tr("Reset camera to default position"));
    m_viewMenu->addAction(m_resetViewAction);

    // OSGWidget::fitToView() 早已实现（加载后自动调用），但此前没有手动入口，
    // 模型被相机裁切时用户只能反复滚轮试探；补一个菜单项与快捷键
    m_fitViewAction = new QAction(tr("Fit View"), this);
    setThemedIcon(m_fitViewAction, QStringLiteral(":/icons/fit-view.svg"));
    m_fitViewAction->setShortcut(QKeySequence("Ctrl+F"));
    m_fitViewAction->setStatusTip(tr("Fit the model to the view"));
    m_viewMenu->addAction(m_fitViewAction);

    m_viewMenu->addSeparator();

    m_displayModeMenu = m_viewMenu->addMenu(tr("Display Mode"));
    setThemedIcon(m_displayModeMenu, QStringLiteral(":/icons/display-mode.svg"));
    m_displayModeGroup = new QActionGroup(this);
    m_displayModeGroup->setExclusive(true);

    // 数字键 1-4 已分配给相机操纵器，显示模式不再占用快捷键：实体/线框/点
    // 由 3D 视图里的 W 键循环切换（见 m_cycleDisplayModeAction）
    m_solidAction = new QAction(tr("Solid"), m_displayModeGroup);
    m_solidAction->setObjectName(QStringLiteral("actSolidDisplay"));
    setThemedIcon(m_solidAction, QStringLiteral(":/icons/solid.svg"));
    m_solidAction->setCheckable(true);
    m_solidAction->setChecked(true);
    m_solidAction->setStatusTip(tr("Render models as filled surfaces"));
    m_displayModeMenu->addAction(m_solidAction);

    m_wireframeAction = new QAction(tr("Wireframe"), m_displayModeGroup);
    m_wireframeAction->setObjectName(QStringLiteral("actWireframeDisplay"));
    setThemedIcon(m_wireframeAction, QStringLiteral(":/icons/wireframe.svg"));
    m_wireframeAction->setCheckable(true);
    m_wireframeAction->setStatusTip(tr("Render models as wireframe"));
    m_displayModeMenu->addAction(m_wireframeAction);

    m_pointsAction = new QAction(tr("Points"), m_displayModeGroup);
    m_pointsAction->setObjectName(QStringLiteral("actPointsDisplay"));
    setThemedIcon(m_pointsAction, QStringLiteral(":/icons/points.svg"));
    m_pointsAction->setCheckable(true);
    m_pointsAction->setStatusTip(tr("Render models as points"));
    m_displayModeMenu->addAction(m_pointsAction);

    m_solidWireframeAction = new QAction(tr("Solid + Wireframe"), m_displayModeGroup);
    m_solidWireframeAction->setObjectName(QStringLiteral("actSolidWireframeDisplay"));
    setThemedIcon(m_solidWireframeAction, QStringLiteral(":/icons/solidwireframe.svg"));
    m_solidWireframeAction->setCheckable(true);
    m_solidWireframeAction->setStatusTip(tr("Render models solid with a wireframe overlay"));
    m_displayModeMenu->addAction(m_solidWireframeAction);

    m_displayModeMenu->addSeparator();

    m_cycleDisplayModeAction = new QAction(tr("Cycle Display Mode (W)"), this);
    m_cycleDisplayModeAction->setObjectName(QStringLiteral("actCycleDisplayMode"));
    setThemedIcon(m_cycleDisplayModeAction, QStringLiteral(":/icons/cycle.svg"));
    m_cycleDisplayModeAction->setStatusTip(tr("Cycle Solid / Wireframe / Points with the W key in the 3D view"));
    m_displayModeMenu->addAction(m_cycleDisplayModeAction);

    // 相机操纵器：数字键 1-4 与 osgViewer 示例一致。快捷键挂在 OSG 控件上
    // （Qt::WidgetShortcut），因此只在 3D 视图获得焦点时生效。
    m_cameraManipulatorMenu = m_viewMenu->addMenu(tr("Camera Manipulator"));
    setThemedIcon(m_cameraManipulatorMenu, QStringLiteral(":/icons/camera.svg"));
    m_manipulatorGroup = new QActionGroup(this);
    m_manipulatorGroup->setExclusive(true);

    auto addManipulatorAction = [this](const QString& objectName, const QString& text,
                                       const QString& key, const QString& iconPath,
                                       OSGWidget::ManipulatorType type) {
        QAction* action = new QAction(text, m_manipulatorGroup);
        action->setObjectName(objectName);
        setThemedIcon(action, iconPath);
        action->setCheckable(true);
        action->setChecked(type == OSGWidget::Trackball);
        action->setShortcut(QKeySequence(key));
        action->setShortcutContext(Qt::WidgetShortcut);
        action->setData(static_cast<int>(type));
        m_cameraManipulatorMenu->addAction(action);
        m_osgWidget->addAction(action);
        return action;
    };
    m_trackballManipulatorAction = addManipulatorAction(QStringLiteral("actTrackballManipulator"), tr("Trackball"), QStringLiteral("1"), QStringLiteral(":/icons/trackball.svg"), OSGWidget::Trackball);
    m_flightManipulatorAction    = addManipulatorAction(QStringLiteral("actFlightManipulator"),    tr("Flight"),    QStringLiteral("2"), QStringLiteral(":/icons/flight.svg"),    OSGWidget::Flight);
    m_driveManipulatorAction     = addManipulatorAction(QStringLiteral("actDriveManipulator"),     tr("Drive"),     QStringLiteral("3"), QStringLiteral(":/icons/drive.svg"),     OSGWidget::Drive);
    m_terrainManipulatorAction   = addManipulatorAction(QStringLiteral("actTerrainManipulator"),   tr("Terrain"),   QStringLiteral("4"), QStringLiteral(":/icons/terrain.svg"),   OSGWidget::Terrain);

    // 渲染开关：与键盘 l/t/b/e 共用同一份状态（OSGWidget 发出信号后同步勾选）
    m_renderOptionsMenu = m_viewMenu->addMenu(tr("Render Options"));
    setThemedIcon(m_renderOptionsMenu, QStringLiteral(":/icons/render-options.svg"));

    m_lightingAction = new QAction(tr("Lighting (L)"), this);
    m_lightingAction->setObjectName(QStringLiteral("actLighting"));
    setThemedIcon(m_lightingAction, QStringLiteral(":/icons/light.svg"));
    m_lightingAction->setCheckable(true);
    m_lightingAction->setChecked(true);
    m_lightingAction->setStatusTip(tr("Toggle scene lighting"));
    m_renderOptionsMenu->addAction(m_lightingAction);

    m_texturesAction = new QAction(tr("Textures (T)"), this);
    m_texturesAction->setObjectName(QStringLiteral("actTextures"));
    setThemedIcon(m_texturesAction, QStringLiteral(":/icons/handler-texture.svg"));
    m_texturesAction->setCheckable(true);
    m_texturesAction->setChecked(true);
    m_texturesAction->setStatusTip(tr("Toggle model textures"));
    m_renderOptionsMenu->addAction(m_texturesAction);

    m_backfaceAction = new QAction(tr("Backface Drawing (B)"), this);
    m_backfaceAction->setObjectName(QStringLiteral("actBackfaceDrawing"));
    setThemedIcon(m_backfaceAction, QStringLiteral(":/icons/backface.svg"));
    m_backfaceAction->setCheckable(true);
    m_backfaceAction->setChecked(true);
    m_backfaceAction->setStatusTip(tr("Draw both sides of surfaces (off = cull back faces)"));
    m_renderOptionsMenu->addAction(m_backfaceAction);

    m_renderOptionsMenu->addSeparator();

    m_offscreenFramebufferAction = new QAction(tr("Offscreen Framebuffer (E)"), this);
    m_offscreenFramebufferAction->setObjectName(QStringLiteral("actOffscreenFramebuffer"));
    setThemedIcon(m_offscreenFramebufferAction, QStringLiteral(":/icons/framebuffer.svg"));
    m_offscreenFramebufferAction->setCheckable(true);
    m_offscreenFramebufferAction->setStatusTip(tr("Render through the offscreen RTT framebuffer instead of drawing directly"));
    m_renderOptionsMenu->addAction(m_offscreenFramebufferAction);

    m_viewMenu->addSeparator();

    // View -> Panels：各 Dock 的显示开关统一收进子菜单（内容在
    // setupDockWidgets 中填充）。此前 6 个开关平铺在 View 菜单里，
    // 与相机/显示操作混在一起且会随面板增多无限变长。
    m_panelsMenu = m_viewMenu->addMenu(tr("Panels"));
    setThemedIcon(m_panelsMenu, QStringLiteral(":/icons/panels.svg"));

    m_viewMenu->addSeparator();

    m_fullScreenAction = new QAction(tr("Full Screen"), this);
    setThemedIcon(m_fullScreenAction, QStringLiteral(":/icons/fullscreen.svg"));
    m_fullScreenAction->setShortcut(QKeySequence::FullScreen);
    m_fullScreenAction->setCheckable(true);
    m_fullScreenAction->setStatusTip(tr("Toggle full screen mode"));
    m_viewMenu->addAction(m_fullScreenAction);

    // Tools menu
    m_toolsMenu = menuBar()->addMenu(tr("&Tools"));

    m_screenshotAction = new QAction(tr("Take Screenshot"), this);
    setThemedIcon(m_screenshotAction, QStringLiteral(":/icons/screenshot.svg"));
    m_screenshotAction->setShortcut(QKeySequence("Ctrl+P"));
    m_screenshotAction->setStatusTip(tr("Save screenshot to file"));
    m_toolsMenu->addAction(m_screenshotAction);

    m_batchConvertAction = new QAction(tr("Format Conversion..."), this);
    setThemedIcon(m_batchConvertAction, QStringLiteral(":/icons/batch-convert.svg"));
    m_batchConvertAction->setStatusTip(tr("Convert models, images, vectors and rasters between different formats"));
    m_toolsMenu->addAction(m_batchConvertAction);

    // OSG Handler menu under Tools。
    // 这些菜单项不再声明 Qt 快捷键：按键统一由 OSGWidget::keyPressEvent 转发
    // 给 osgViewer 内置 handler，QAction 若也抢同一个键，会先把事件吃掉，
    // 导致 'S'/'Z'/'<'/'>' 等大小写或符号键永远到不了 handler。
    m_handlerMenu = m_toolsMenu->addMenu(tr("OSG &Handlers"));
    setThemedIcon(m_handlerMenu, QStringLiteral(":/icons/handlers.svg"));

    m_toggleStatsAction = new QAction(tr("Toggle Stats (S)"), this);
    setThemedIcon(m_toggleStatsAction, QStringLiteral(":/icons/handler-stats.svg"));
    m_toggleStatsAction->setStatusTip(tr("Toggle on-screen statistics display (S), Shift+S prints to console"));
    m_handlerMenu->addAction(m_toggleStatsAction);

    m_toggleHelpAction = new QAction(tr("Toggle Help (H)"), this);
    setThemedIcon(m_toggleHelpAction, QStringLiteral(":/icons/help.svg"));
    m_toggleHelpAction->setStatusTip(tr("Toggle on-screen help display"));
    m_handlerMenu->addAction(m_toggleHelpAction);

    m_captureScreenAction = new QAction(tr("Screen Capture (C)"), this);
    setThemedIcon(m_captureScreenAction, QStringLiteral(":/icons/handler-screencapture.svg"));
    m_captureScreenAction->setStatusTip(tr("Capture screenshot via OSG handler"));
    m_handlerMenu->addAction(m_captureScreenAction);

    m_handlerMenu->addSeparator();

    m_cycleThreadingAction = new QAction(tr("Cycle Threading Model (M)"), this);
    setThemedIcon(m_cycleThreadingAction, QStringLiteral(":/icons/handler-threading.svg"));
    m_cycleThreadingAction->setStatusTip(tr("Change OSG threading model"));
    m_handlerMenu->addAction(m_cycleThreadingAction);

    m_increaseLODAction = new QAction(tr("Increase LOD Scale (*)"), this);
    setThemedIcon(m_increaseLODAction, QStringLiteral(":/icons/lod-increase.svg"));
    m_increaseLODAction->setStatusTip(tr("Increase level-of-detail scale (* or +)"));
    m_handlerMenu->addAction(m_increaseLODAction);

    m_decreaseLODAction = new QAction(tr("Decrease LOD Scale (/)"), this);
    setThemedIcon(m_decreaseLODAction, QStringLiteral(":/icons/lod-decrease.svg"));
    m_decreaseLODAction->setStatusTip(tr("Decrease level-of-detail scale (/ or -)"));
    m_handlerMenu->addAction(m_decreaseLODAction);

    m_handlerMenu->addSeparator();

    // 相机路径动画：Z 开始/结束录制，Shift+Z 回放（录到临时目录里的 .path）
    m_recordCameraPathAction = new QAction(tr("Record Camera Path (Z)"), this);
    setThemedIcon(m_recordCameraPathAction, QStringLiteral(":/icons/record.svg"));
    m_recordCameraPathAction->setStatusTip(tr("Start / stop recording the camera path (saved to the temp folder)"));
    m_handlerMenu->addAction(m_recordCameraPathAction);

    m_playCameraPathAction = new QAction(tr("Play Camera Path (Shift+Z)"), this);
    setThemedIcon(m_playCameraPathAction, QStringLiteral(":/icons/play.svg"));
    m_playCameraPathAction->setStatusTip(tr("Play back the last recorded camera path"));
    m_handlerMenu->addAction(m_playCameraPathAction);

    // Language menu (under Help)
    m_languageMenu = new QMenu(tr("&Language"), this);
    setThemedIcon(m_languageMenu, QStringLiteral(":/icons/language.svg"));
    m_languageGroup = new QActionGroup(this);
    m_languageGroup->setExclusive(true);

    m_chineseAction = new QAction(tr("\u4e2d\u6587"), m_languageGroup);
    setThemedIcon(m_chineseAction, QStringLiteral(":/icons/lang-zh.svg"));
    m_chineseAction->setCheckable(true);
    m_languageMenu->addAction(m_chineseAction);

    m_englishAction = new QAction(tr("English"), m_languageGroup);
    setThemedIcon(m_englishAction, QStringLiteral(":/icons/lang-en.svg"));
    m_englishAction->setCheckable(true);
    m_languageMenu->addAction(m_englishAction);

    // Theme menu (under Help)
    m_themeMenu = new QMenu(tr("&Theme"), this);
    setThemedIcon(m_themeMenu, QStringLiteral(":/icons/theme.svg"));
    m_themeGroup = new QActionGroup(this);
    m_themeGroup->setExclusive(true);

    m_darkThemeAction = new QAction(tr("Dark"), m_themeGroup);
    setThemedIcon(m_darkThemeAction, QStringLiteral(":/icons/theme-dark.svg"));
    m_darkThemeAction->setCheckable(true);
    m_darkThemeAction->setChecked(true);
    m_darkThemeAction->setData(static_cast<int>(Dark));
    m_themeMenu->addAction(m_darkThemeAction);

    m_lightThemeAction = new QAction(tr("Light"), m_themeGroup);
    setThemedIcon(m_lightThemeAction, QStringLiteral(":/icons/light.svg"));
    m_lightThemeAction->setCheckable(true);
    m_lightThemeAction->setData(static_cast<int>(Light));
    m_themeMenu->addAction(m_lightThemeAction);

    m_nordThemeAction = new QAction(tr("Nord"), m_themeGroup);
    setThemedIcon(m_nordThemeAction, QStringLiteral(":/icons/theme-nord.svg"));
    m_nordThemeAction->setCheckable(true);
    m_nordThemeAction->setData(static_cast<int>(Nord));
    m_themeMenu->addAction(m_nordThemeAction);

    m_solarizedThemeAction = new QAction(tr("Solarized"), m_themeGroup);
    setThemedIcon(m_solarizedThemeAction, QStringLiteral(":/icons/theme-solarized.svg"));
    m_solarizedThemeAction->setCheckable(true);
    m_solarizedThemeAction->setData(static_cast<int>(Solarized));
    m_themeMenu->addAction(m_solarizedThemeAction);

    // Help menu
    m_helpMenu = menuBar()->addMenu(tr("&Help"));
    m_helpMenu->addMenu(m_languageMenu);
    m_helpMenu->addMenu(m_themeMenu);
    m_helpMenu->addSeparator();

    m_aboutAction = new QAction(tr("About"), this);
    setThemedIcon(m_aboutAction, QStringLiteral(":/icons/about.svg"));
    m_aboutAction->setStatusTip(tr("About PicModelViewer"));
    m_helpMenu->addAction(m_aboutAction);
}

void MainWindow::setupToolBar()
{
    QToolBar* toolBar = addToolBar(tr("Main Toolbar"));
    toolBar->setObjectName(QStringLiteral("mainToolBar"));
    toolBar->setMovable(false);
    toolBar->setFloatable(false);
    toolBar->setIconSize(QSize(22, 22));
    // 图标在上 + 短标题在下：用户无需悬停即可识别按钮用途
    toolBar->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);

    // iconText 只影响工具栏按钮，菜单项仍显示完整文本
    updateToolBarTexts();

    // 按任务分组：文件 → 浏览 → 视图 → 编辑 → 显示模式 → 工具
    toolBar->addAction(m_openAction);
    toolBar->addAction(m_importAction);
    toolBar->addSeparator();
    toolBar->addAction(m_prevFileAction);
    toolBar->addAction(m_nextFileAction);
    toolBar->addSeparator();
    toolBar->addAction(m_resetViewAction);
    toolBar->addSeparator();
    toolBar->addAction(m_undoAction);
    toolBar->addAction(m_redoAction);
    toolBar->addSeparator();
    toolBar->addAction(m_solidAction);
    toolBar->addAction(m_wireframeAction);
    toolBar->addAction(m_pointsAction);
    toolBar->addAction(m_solidWireframeAction);
    toolBar->addSeparator();
    toolBar->addAction(m_screenshotAction);
    toolBar->addAction(m_fullScreenAction);
    toolBar->addSeparator();
    toolBar->addAction(m_batchConvertAction);
    toolBar->addAction(m_preProcessDock->toggleViewAction());
    toolBar->addAction(m_postProcessDock->toggleViewAction());
}

void MainWindow::updateToolBarTexts()
{
    // 工具栏用短标题，避免按钮过宽；菜单项保持原有完整文本
    m_openAction->setIconText(tr("Open"));
    m_importAction->setIconText(tr("Import"));
    m_prevFileAction->setIconText(tr("Previous"));
    m_nextFileAction->setIconText(tr("Next"));
    m_resetViewAction->setIconText(tr("Reset View"));
    m_undoAction->setIconText(tr("Undo"));
    m_redoAction->setIconText(tr("Redo"));
    m_solidAction->setIconText(tr("Solid"));
    m_wireframeAction->setIconText(tr("Wireframe"));
    m_pointsAction->setIconText(tr("Points"));
    m_solidWireframeAction->setIconText(tr("Solid + Wire"));
    m_screenshotAction->setIconText(tr("Screenshot"));
    m_fullScreenAction->setIconText(tr("Full Screen"));
    m_batchConvertAction->setIconText(tr("Convert"));
    m_preProcessDock->toggleViewAction()->setIconText(tr("Effects"));
    m_postProcessDock->toggleViewAction()->setIconText(tr("Filters"));
}

void MainWindow::switchLanguage()
{
    // Handled by action group
}

void MainWindow::showAbout()
{
    QMessageBox::about(this, tr("About PicModelViewer"),
        tr("Universal 3D Model Viewer") + "\n\n" +
        tr("Version") + ": " + QCoreApplication::applicationVersion() + "\n\n" +
        tr("A universal 3D model viewer based on Qt, OSG and Assimp."));
}

void MainWindow::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange)
    {
        // Retranslate all UI elements
        m_fileMenu->setTitle(tr("&File"));
        m_editMenu->setTitle(tr("&Edit"));
        m_viewMenu->setTitle(tr("&View"));
        m_toolsMenu->setTitle(tr("&Tools"));
        m_handlerMenu->setTitle(tr("OSG &Handlers"));
        m_languageMenu->setTitle(tr("&Language"));
        m_helpMenu->setTitle(tr("&Help"));
        m_themeMenu->setTitle(tr("&Theme"));

        m_openAction->setText(tr("&Open Data..."));
        m_openAction->setStatusTip(tr("Open one or more data files (models, vectors or images)"));
        m_importAction->setText(tr("&Import Data..."));
        m_importAction->setStatusTip(tr("Append models or vectors to the current view (images cannot be imported)"));
        m_prevFileAction->setText(tr("Previous File"));
        m_prevFileAction->setStatusTip(tr("Open previous model file in directory"));
        m_nextFileAction->setText(tr("Next File"));
        m_nextFileAction->setStatusTip(tr("Open next model file in directory"));
        m_closeAction->setText(tr("&Close"));
        m_closeAction->setStatusTip(tr("Close current model"));
        if (m_exportSceneAction) {
            m_exportSceneAction->setText(tr("&Export Scene..."));
            m_exportSceneAction->setStatusTip(tr("Export the current scene to a file"));
        }
        m_exitAction->setText(tr("E&xit"));
        m_exitAction->setStatusTip(tr("Exit application"));
        m_resetViewAction->setText(tr("Reset View"));
        m_resetViewAction->setStatusTip(tr("Reset camera to default position"));
        m_fitViewAction->setText(tr("Fit View"));
        m_fitViewAction->setStatusTip(tr("Fit the model to the view"));
        m_panelsMenu->setTitle(tr("Panels"));
        m_fullScreenAction->setText(tr("Full Screen"));
        m_fullScreenAction->setStatusTip(tr("Toggle full screen mode"));
        m_screenshotAction->setText(tr("Take Screenshot"));
        m_screenshotAction->setStatusTip(tr("Save screenshot to file"));
        if (m_batchConvertAction) {
            m_batchConvertAction->setText(tr("Format Conversion..."));
            m_batchConvertAction->setStatusTip(tr("Convert models, images, vectors and rasters between different formats"));
        }
        m_aboutAction->setText(tr("About"));
        m_aboutAction->setStatusTip(tr("About PicModelViewer"));

        // 撤销/重做动作文本由 QUndoStack 管理，语言切换时需要重置前缀；
        // 下一次 undo 栈变化会重新拼出“撤销 <命令名>”的完整文本
        m_undoAction->setText(tr("&Undo"));
        m_undoAction->setStatusTip(tr("Undo last edit"));
        m_redoAction->setText(tr("&Redo"));
        m_redoAction->setStatusTip(tr("Redo last undone edit"));

        // 节点编辑动作
        m_deleteNodeAction->setText(tr("Delete Node"));
        m_deleteNodeAction->setStatusTip(tr("Delete selected node from scene"));
        m_hideNodeAction->setText(tr("Hide/Show Node"));
        m_hideNodeAction->setStatusTip(tr("Toggle visibility of selected node"));
        m_duplicateNodeAction->setText(tr("Duplicate Node"));
        m_duplicateNodeAction->setStatusTip(tr("Duplicate selected node"));

        // OSG Handlers 子菜单
        m_toggleStatsAction->setText(tr("Toggle Stats (S)"));
        m_toggleStatsAction->setStatusTip(tr("Toggle on-screen statistics display (S), Shift+S prints to console"));
        m_toggleHelpAction->setText(tr("Toggle Help (H)"));
        m_toggleHelpAction->setStatusTip(tr("Toggle on-screen help display"));
        m_captureScreenAction->setText(tr("Screen Capture (C)"));
        m_captureScreenAction->setStatusTip(tr("Capture screenshot via OSG handler"));
        m_cycleThreadingAction->setText(tr("Cycle Threading Model (M)"));
        m_cycleThreadingAction->setStatusTip(tr("Change OSG threading model"));
        m_increaseLODAction->setText(tr("Increase LOD Scale (*)"));
        m_increaseLODAction->setStatusTip(tr("Increase level-of-detail scale (* or +)"));
        m_decreaseLODAction->setText(tr("Decrease LOD Scale (/)"));
        m_decreaseLODAction->setStatusTip(tr("Decrease level-of-detail scale (/ or -)"));
        m_recordCameraPathAction->setText(tr("Record Camera Path (Z)"));
        m_recordCameraPathAction->setStatusTip(tr("Start / stop recording the camera path (saved to the temp folder)"));
        m_playCameraPathAction->setText(tr("Play Camera Path (Shift+Z)"));
        m_playCameraPathAction->setStatusTip(tr("Play back the last recorded camera path"));

        // 相机操纵器 / 渲染开关子菜单
        m_cameraManipulatorMenu->setTitle(tr("Camera Manipulator"));
        m_trackballManipulatorAction->setText(tr("Trackball"));
        m_flightManipulatorAction->setText(tr("Flight"));
        m_driveManipulatorAction->setText(tr("Drive"));
        m_terrainManipulatorAction->setText(tr("Terrain"));

        m_renderOptionsMenu->setTitle(tr("Render Options"));
        m_lightingAction->setText(tr("Lighting (L)"));
        m_lightingAction->setStatusTip(tr("Toggle scene lighting"));
        m_texturesAction->setText(tr("Textures (T)"));
        m_texturesAction->setStatusTip(tr("Toggle model textures"));
        m_backfaceAction->setText(tr("Backface Drawing (B)"));
        m_backfaceAction->setStatusTip(tr("Draw both sides of surfaces (off = cull back faces)"));
        m_offscreenFramebufferAction->setText(tr("Offscreen Framebuffer (E)"));
        m_offscreenFramebufferAction->setStatusTip(tr("Render through the offscreen RTT framebuffer instead of drawing directly"));

        m_recentFilesMenu->setTitle(tr("&Recent Files"));
        m_clearRecentAction->setText(tr("Clear Recent"));
        m_displayModeMenu->setTitle(tr("Display Mode"));

        m_solidAction->setText(tr("Solid"));
        m_wireframeAction->setText(tr("Wireframe"));
        m_pointsAction->setText(tr("Points"));
        m_solidWireframeAction->setText(tr("Solid + Wireframe"));
        m_cycleDisplayModeAction->setText(tr("Cycle Display Mode (W)"));
        m_cycleDisplayModeAction->setStatusTip(tr("Cycle Solid / Wireframe / Points with the W key in the 3D view"));

        // 工具栏短标题跟随语言切换
        updateToolBarTexts();

        m_chineseAction->setText(tr("\u4e2d\u6587"));
        m_englishAction->setText(tr("English"));

        m_darkThemeAction->setText(tr("Dark"));
        m_lightThemeAction->setText(tr("Light"));
        m_nordThemeAction->setText(tr("Nord"));
        m_solarizedThemeAction->setText(tr("Solarized"));

        m_statusLabel->setText(m_currentFilePath.isEmpty()
                                   ? tr("Ready")
                                   : tr("Loaded: %1").arg(QFileInfo(m_currentFilePath).fileName()));
        updateStatsLabels();

        // Retranslate dock widgets
        // 各 Dock 在自身 changeEvent 中重译标题与 View 菜单项（使用各自上下文）；
        // 这里只处理由 MainWindow 创建的普通 Dock
        if (m_historyDock)
        {
            m_historyDock->setWindowTitle(tr("History"));
            m_historyDock->toggleViewAction()->setText(tr("History"));
            if (m_historyEmpty)
                m_historyEmpty->setText(tr("No operations yet"));
        }
        if (m_coordLabel) {
            m_coordLabel->setText(tr("X: --  Y: --  Z: --"));
            m_coordLabel->setToolTip(tr("World position under the cursor"));
        }

        // Update recent files menu
        updateRecentFiles();

        // Update file nav label
        updateFileNavState();

        // Retranslate welcome page
        if (m_welcomeWidget)
            m_welcomeWidget->retranslateUI();
    }
    QMainWindow::changeEvent(event);
}

void MainWindow::retranslateUI()
{
    // Qt automatically sends LanguageChange event when translator is installed/removed.
    // The changeEvent handler will process the translation update.
    // No need to manually send the event again.
}
