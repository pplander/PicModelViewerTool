// 菜单栏、工具栏、语言/主题切换与偏好设置入口
// 由 MainWindow.cpp 按职责拆分（纯成员函数搬迁，无逻辑改动）；
// 语言切换后的文本重译在 MainWindowRetranslate.cpp。

#include "ui/MainWindow.h"
#include "render/OSGWidget.h"
#include "loader/ModelLoader.h"
#include "loader/AsyncModelLoader.h"
#include "ui/ModelInfoDock.h"
#include "ui/SceneTreeDock.h"
#include "ui/NodeEditorDock.h"
#include "ui/PreProcessDock.h"
#include "ui/PostProcessDock.h"
#include "ui/SectionDock.h"
#include "commands/EditCommand.h"
#include "core/FormatRegistry.h"
#include "core/I18nManager.h"
#include "core/Logger.h"
#include "core/PathUtils.h"
#include "core/SettingsService.h"
#include "ui/WelcomeWidget.h"
#include "ui/RenderOptionsBinder.h"
#include "ui/ThemeController.h"
#include "ui/RecentFiles.h"
#include "ui/BatchConvertDialog.h"
#include "ui/PreferencesDialog.h"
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
    ThemeController::setThemedIcon(m_openAction, QStringLiteral(":/icons/open.svg"));
    m_openAction->setShortcut(QKeySequence::Open);
    m_openAction->setStatusTip(tr("Open one or more data files (models, vectors or images)"));
    m_fileMenu->addAction(m_openAction);

    m_importAction = new QAction(tr("&Import Data..."), this);
    ThemeController::setThemedIcon(m_importAction, QStringLiteral(":/icons/import.svg"));
    m_importAction->setShortcut(QKeySequence("Ctrl+I"));
    m_importAction->setStatusTip(tr("Append models or vectors to the current view (images cannot be imported)"));
    m_fileMenu->addAction(m_importAction);

    m_recentFilesMenu = m_fileMenu->addMenu(tr("&Recent Files"));
    ThemeController::setThemedIcon(m_recentFilesMenu, QStringLiteral(":/icons/recent.svg"));
    m_clearRecentAction = new QAction(tr("Clear Recent"), this);
    ThemeController::setThemedIcon(m_clearRecentAction, QStringLiteral(":/icons/clear-recent.svg"));
    m_recentFilesMenu->addAction(m_clearRecentAction);

    m_fileMenu->addSeparator();

    m_prevFileAction = new QAction(tr("Previous File"), this);
    ThemeController::setThemedIcon(m_prevFileAction, QStringLiteral(":/icons/prev.svg"));
    m_prevFileAction->setShortcut(QKeySequence("Alt+Left"));
    m_prevFileAction->setStatusTip(tr("Open previous model file in directory"));
    m_prevFileAction->setEnabled(false);
    m_prevFileAction->setAutoRepeat(false);
    m_fileMenu->addAction(m_prevFileAction);

    m_nextFileAction = new QAction(tr("Next File"), this);
    ThemeController::setThemedIcon(m_nextFileAction, QStringLiteral(":/icons/next.svg"));
    m_nextFileAction->setShortcut(QKeySequence("Alt+Right"));
    m_nextFileAction->setStatusTip(tr("Open next model file in directory"));
    m_nextFileAction->setEnabled(false);
    m_nextFileAction->setAutoRepeat(false);
    m_fileMenu->addAction(m_nextFileAction);

    m_fileMenu->addSeparator();

    m_closeAction = new QAction(tr("&Close"), this);
    ThemeController::setThemedIcon(m_closeAction, QStringLiteral(":/icons/close.svg"));
    m_closeAction->setShortcut(QKeySequence::Close);
    m_closeAction->setStatusTip(tr("Close current model"));
    m_fileMenu->addAction(m_closeAction);

    m_exportSceneAction = new QAction(tr("&Export Scene..."), this);
    ThemeController::setThemedIcon(m_exportSceneAction, QStringLiteral(":/icons/export.svg"));
    m_exportSceneAction->setShortcut(QKeySequence("Ctrl+E"));
    m_exportSceneAction->setStatusTip(tr("Export the current scene to a file"));
    m_fileMenu->addAction(m_exportSceneAction);

    m_fileMenu->addSeparator();

    m_exitAction = new QAction(tr("E&xit"), this);
    ThemeController::setThemedIcon(m_exitAction, QStringLiteral(":/icons/exit.svg"));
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
    ThemeController::setThemedIcon(m_undoAction, QStringLiteral(":/icons/undo.svg"));
    m_editMenu->addAction(m_undoAction);

    m_redoAction = m_undoStack->createRedoAction(this, tr("&Redo"));
    m_redoAction->setShortcut(QKeySequence::Redo);
    m_redoAction->setStatusTip(tr("Redo last undone edit"));
    ThemeController::setThemedIcon(m_redoAction, QStringLiteral(":/icons/redo.svg"));
    m_editMenu->addAction(m_redoAction);

    m_editMenu->addSeparator();

    m_deleteNodeAction = new QAction(tr("Delete Node"), this);
    ThemeController::setThemedIcon(m_deleteNodeAction, QStringLiteral(":/icons/delete-node.svg"));
    m_deleteNodeAction->setShortcut(QKeySequence::Delete);
    m_deleteNodeAction->setStatusTip(tr("Delete selected node from scene"));
    m_editMenu->addAction(m_deleteNodeAction);

    m_hideNodeAction = new QAction(tr("Hide/Show Node"), this);
    ThemeController::setThemedIcon(m_hideNodeAction, QStringLiteral(":/icons/hide-node.svg"));
    m_hideNodeAction->setShortcut(QKeySequence("Ctrl+H"));
    m_hideNodeAction->setStatusTip(tr("Toggle visibility of selected node"));
    m_editMenu->addAction(m_hideNodeAction);

    m_duplicateNodeAction = new QAction(tr("Duplicate Node"), this);
    ThemeController::setThemedIcon(m_duplicateNodeAction, QStringLiteral(":/icons/duplicate-node.svg"));
    m_duplicateNodeAction->setShortcut(QKeySequence("Ctrl+D"));
    m_duplicateNodeAction->setStatusTip(tr("Duplicate selected node"));
    m_editMenu->addAction(m_duplicateNodeAction);

    // View menu
    m_viewMenu = menuBar()->addMenu(tr("&View"));

    m_resetViewAction = new QAction(tr("Reset View"), this);
    ThemeController::setThemedIcon(m_resetViewAction, QStringLiteral(":/icons/home.svg"));
    m_resetViewAction->setShortcut(QKeySequence("Home"));
    m_resetViewAction->setStatusTip(tr("Reset camera to default position"));
    m_viewMenu->addAction(m_resetViewAction);

    // OSGWidget::fitToView() 早已实现（加载后自动调用），但此前没有手动入口，
    // 模型被相机裁切时用户只能反复滚轮试探；补一个菜单项与快捷键
    m_fitViewAction = new QAction(tr("Fit View"), this);
    ThemeController::setThemedIcon(m_fitViewAction, QStringLiteral(":/icons/fit-view.svg"));
    m_fitViewAction->setShortcut(QKeySequence("Ctrl+F"));
    m_fitViewAction->setStatusTip(tr("Fit the model to the view"));
    m_viewMenu->addAction(m_fitViewAction);

    m_viewMenu->addSeparator();

    // 标准视图：前/后/左/右/顶/底 + 等轴测。相机方位与取景距离由
    // OSGWidget::setStandardView() 统一计算，菜单只负责勾选状态
    m_standardViewMenu = m_viewMenu->addMenu(tr("Standard Views"));
    ThemeController::setThemedIcon(m_standardViewMenu, QStringLiteral(":/icons/camera.svg"));
    m_standardViewGroup = new QActionGroup(this);
    m_standardViewGroup->setExclusive(true);

    auto addStandardViewAction = [this](const QString& objectName, const QString& text,
                                        OSGWidget::StandardView view) {
        auto* action = new QAction(text, m_standardViewGroup);
        action->setObjectName(objectName);
        action->setCheckable(true);
        action->setChecked(view == OSGWidget::FrontView);
        action->setData(static_cast<int>(view));
        ThemeController::setThemedIcon(action, QStringLiteral(":/icons/view-cube.svg"));
        m_standardViewMenu->addAction(action);
        return action;
    };
    addStandardViewAction(QStringLiteral("actFrontView"),     tr("Front"),      OSGWidget::FrontView);
    addStandardViewAction(QStringLiteral("actBackView"),      tr("Back"),       OSGWidget::BackView);
    addStandardViewAction(QStringLiteral("actLeftView"),      tr("Left"),       OSGWidget::LeftView);
    addStandardViewAction(QStringLiteral("actRightView"),     tr("Right"),      OSGWidget::RightView);
    addStandardViewAction(QStringLiteral("actTopView"),       tr("Top"),        OSGWidget::TopView);
    addStandardViewAction(QStringLiteral("actBottomView"),    tr("Bottom"),     OSGWidget::BottomView);
    addStandardViewAction(QStringLiteral("actIsometricView"), tr("Isometric"),  OSGWidget::IsometricView);

    m_orthographicAction = new QAction(tr("Orthographic Projection"), this);
    m_orthographicAction->setObjectName(QStringLiteral("actOrthographic"));
    ThemeController::setThemedIcon(m_orthographicAction, QStringLiteral(":/icons/display-mode.svg"));
    m_orthographicAction->setCheckable(true);
    m_orthographicAction->setStatusTip(tr("Switch the camera between perspective and orthographic projection"));
    m_viewMenu->addAction(m_orthographicAction);

    m_viewMenu->addSeparator();

    m_displayModeMenu = m_viewMenu->addMenu(tr("Display Mode"));
    ThemeController::setThemedIcon(m_displayModeMenu, QStringLiteral(":/icons/display-mode.svg"));
    m_displayModeGroup = new QActionGroup(this);
    m_displayModeGroup->setExclusive(true);

    // 数字键 1-4 已分配给相机操纵器，显示模式不再占用快捷键：实体/线框/点
    // 由 3D 视图里的 W 键循环切换（见 m_cycleDisplayModeAction）
    m_solidAction = new QAction(tr("Solid"), m_displayModeGroup);
    m_solidAction->setObjectName(QStringLiteral("actSolidDisplay"));
    ThemeController::setThemedIcon(m_solidAction, QStringLiteral(":/icons/solid.svg"));
    m_solidAction->setCheckable(true);
    m_solidAction->setChecked(true);
    m_solidAction->setStatusTip(tr("Render models as filled surfaces"));
    m_displayModeMenu->addAction(m_solidAction);

    m_wireframeAction = new QAction(tr("Wireframe"), m_displayModeGroup);
    m_wireframeAction->setObjectName(QStringLiteral("actWireframeDisplay"));
    ThemeController::setThemedIcon(m_wireframeAction, QStringLiteral(":/icons/wireframe.svg"));
    m_wireframeAction->setCheckable(true);
    m_wireframeAction->setStatusTip(tr("Render models as wireframe"));
    m_displayModeMenu->addAction(m_wireframeAction);

    m_pointsAction = new QAction(tr("Points"), m_displayModeGroup);
    m_pointsAction->setObjectName(QStringLiteral("actPointsDisplay"));
    ThemeController::setThemedIcon(m_pointsAction, QStringLiteral(":/icons/points.svg"));
    m_pointsAction->setCheckable(true);
    m_pointsAction->setStatusTip(tr("Render models as points"));
    m_displayModeMenu->addAction(m_pointsAction);

    m_solidWireframeAction = new QAction(tr("Solid + Wireframe"), m_displayModeGroup);
    m_solidWireframeAction->setObjectName(QStringLiteral("actSolidWireframeDisplay"));
    ThemeController::setThemedIcon(m_solidWireframeAction, QStringLiteral(":/icons/solidwireframe.svg"));
    m_solidWireframeAction->setCheckable(true);
    m_solidWireframeAction->setStatusTip(tr("Render models solid with a wireframe overlay"));
    m_displayModeMenu->addAction(m_solidWireframeAction);

    m_displayModeMenu->addSeparator();

    m_cycleDisplayModeAction = new QAction(tr("Cycle Display Mode (W)"), this);
    m_cycleDisplayModeAction->setObjectName(QStringLiteral("actCycleDisplayMode"));
    ThemeController::setThemedIcon(m_cycleDisplayModeAction, QStringLiteral(":/icons/cycle.svg"));
    m_cycleDisplayModeAction->setStatusTip(tr("Cycle Solid / Wireframe / Points with the W key in the 3D view"));
    m_displayModeMenu->addAction(m_cycleDisplayModeAction);

    // 相机操纵器：数字键 1-4 与 osgViewer 示例一致。快捷键挂在 OSG 控件上
    // （Qt::WidgetShortcut），因此只在 3D 视图获得焦点时生效。
    m_cameraManipulatorMenu = m_viewMenu->addMenu(tr("Camera Manipulator"));
    ThemeController::setThemedIcon(m_cameraManipulatorMenu, QStringLiteral(":/icons/camera.svg"));
    m_manipulatorGroup = new QActionGroup(this);
    m_manipulatorGroup->setExclusive(true);

    auto addManipulatorAction = [this](const QString& objectName, const QString& text,
                                       const QString& key, const QString& iconPath,
                                       OSGWidget::ManipulatorType type) {
        QAction* action = new QAction(text, m_manipulatorGroup);
        action->setObjectName(objectName);
        ThemeController::setThemedIcon(action, iconPath);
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

    // 渲染开关：与键盘 l/t/b/e 共用同一份状态（OSGWidget 发出信号后同步勾选）。
    // 菜单项创建与双向绑定都在 RenderOptionsBinder 里，这里只提供挂载点。
    m_renderOptions = new RenderOptionsBinder(m_osgWidget, m_viewMenu->addMenu(QString()), this);

    m_viewMenu->addSeparator();

    // 剖切面显式入口：Panels 里的开关只是 dock 的 toggleViewAction，剖切面板
    // 与滤镜/后处理同属一组标签页，被其他标签页盖住时点击只会隐藏或显示整块
    // 停靠区域，看不到任何变化。菜单与工具栏都改用这个 action，触发时先 show()
    // 再 raise()，把剖切标签页提到最前。
    m_sectionPlaneAction = new QAction(tr("Section Plane"), this);
    m_sectionPlaneAction->setObjectName(QStringLiteral("actSectionPlane"));
    ThemeController::setThemedIcon(m_sectionPlaneAction, QStringLiteral(":/icons/backface.svg"));
    m_sectionPlaneAction->setCheckable(true);
    m_sectionPlaneAction->setStatusTip(tr("Show the section plane panel and enable clipping"));
    m_viewMenu->addAction(m_sectionPlaneAction);

    m_viewMenu->addSeparator();

    // View -> Panels：各 Dock 的显示开关统一收进子菜单（内容在
    // setupDockWidgets 中填充）。此前 6 个开关平铺在 View 菜单里，
    // 与相机/显示操作混在一起且会随面板增多无限变长。
    m_panelsMenu = m_viewMenu->addMenu(tr("Panels"));
    ThemeController::setThemedIcon(m_panelsMenu, QStringLiteral(":/icons/panels.svg"));

    m_viewMenu->addSeparator();

    m_fullScreenAction = new QAction(tr("Full Screen"), this);
    ThemeController::setThemedIcon(m_fullScreenAction, QStringLiteral(":/icons/fullscreen.svg"));
    m_fullScreenAction->setShortcut(QKeySequence::FullScreen);
    m_fullScreenAction->setCheckable(true);
    m_fullScreenAction->setStatusTip(tr("Toggle full screen mode"));
    m_viewMenu->addAction(m_fullScreenAction);

    // Tools menu
    m_toolsMenu = menuBar()->addMenu(tr("&Tools"));

    m_screenshotAction = new QAction(tr("Take Screenshot"), this);
    ThemeController::setThemedIcon(m_screenshotAction, QStringLiteral(":/icons/screenshot.svg"));
    m_screenshotAction->setShortcut(QKeySequence("Ctrl+P"));
    m_screenshotAction->setStatusTip(tr("Save screenshot to file"));
    m_toolsMenu->addAction(m_screenshotAction);

    m_renderImageAction = new QAction(tr("Render Image..."), this);
    m_renderImageAction->setObjectName(QStringLiteral("actRenderImage"));
    ThemeController::setThemedIcon(m_renderImageAction, QStringLiteral(":/icons/screenshot.svg"));
    m_renderImageAction->setStatusTip(tr("Render the current view to an image at a fixed resolution (no UI elements)"));
    m_toolsMenu->addAction(m_renderImageAction);

    m_toolsMenu->addSeparator();

    // 测量工具：左键落点，右键/切模式结束面积多边形，Esc 退出测量
    m_measureMenu = m_toolsMenu->addMenu(tr("Measure"));
    ThemeController::setThemedIcon(m_measureMenu, QStringLiteral(":/icons/fit-view.svg"));
    // 非排他组：再次点击当前项即取消勾选、退出测量模式
    m_measureGroup = new QActionGroup(this);
    m_measureGroup->setExclusive(false);

    auto addMeasureAction = [this](const QString& objectName, const QString& text,
                                   OSGWidget::MeasureMode mode, const QString& iconPath) {
        auto* action = new QAction(text, m_measureGroup);
        action->setObjectName(objectName);
        action->setCheckable(true);
        action->setData(static_cast<int>(mode));
        ThemeController::setThemedIcon(action, iconPath);
        m_measureMenu->addAction(action);
        return action;
    };
    addMeasureAction(QStringLiteral("actMeasureDistance"), tr("Distance"), OSGWidget::MeasureDistance,
                     QStringLiteral(":/icons/measure-distance.svg"));
    addMeasureAction(QStringLiteral("actMeasureAngle"),    tr("Angle"),    OSGWidget::MeasureAngle,
                     QStringLiteral(":/icons/measure-angle.svg"));
    addMeasureAction(QStringLiteral("actMeasureArea"),     tr("Area"),     OSGWidget::MeasureArea,
                     QStringLiteral(":/icons/measure-area.svg"));

    m_measureMenu->addSeparator();

    m_clearMeasureAction = new QAction(tr("Clear Measurements"), this);
    m_clearMeasureAction->setObjectName(QStringLiteral("actClearMeasure"));
    ThemeController::setThemedIcon(m_clearMeasureAction, QStringLiteral(":/icons/clear-recent.svg"));
    m_clearMeasureAction->setStatusTip(tr("Remove all measurement results"));
    m_measureMenu->addAction(m_clearMeasureAction);

    // 显式退出入口：不看帮助也能知道怎么结束测量、恢复鼠标旋转/平移
    m_exitMeasureAction = new QAction(tr("Exit Measure (Esc)"), this);
    m_exitMeasureAction->setObjectName(QStringLiteral("actExitMeasure"));
    ThemeController::setThemedIcon(m_exitMeasureAction, QStringLiteral(":/icons/close.svg"));
    m_exitMeasureAction->setStatusTip(tr("Stop measuring and restore normal mouse navigation"));
    // 没进入测量时退出项无意义，由 measureModeChanged 同步启停
    m_exitMeasureAction->setEnabled(false);
    m_measureMenu->addAction(m_exitMeasureAction);

    m_toolsMenu->addSeparator();

    m_batchConvertAction = new QAction(tr("Format Conversion..."), this);
    ThemeController::setThemedIcon(m_batchConvertAction, QStringLiteral(":/icons/batch-convert.svg"));
    m_batchConvertAction->setStatusTip(tr("Convert models, images, vectors and rasters between different formats"));
    m_toolsMenu->addAction(m_batchConvertAction);

    // 偏好设置：主题 / 撤销上限 / 最近文件 / 按需渲染 / 日志目录集中在此
    m_preferencesAction = new QAction(tr("Preferences..."), this);
    m_preferencesAction->setObjectName(QStringLiteral("actPreferences"));
    ThemeController::setThemedIcon(m_preferencesAction, QStringLiteral(":/icons/preferences.svg"));
    m_preferencesAction->setShortcut(QKeySequence::Preferences);
    m_preferencesAction->setMenuRole(QAction::PreferencesRole);
    m_preferencesAction->setStatusTip(tr("Configure theme, undo steps, recent files and logging"));
    m_toolsMenu->addSeparator();
    m_toolsMenu->addAction(m_preferencesAction);

    // OSG Handler menu under Tools。
    // 这些菜单项不再声明 Qt 快捷键：按键统一由 OSGWidget::keyPressEvent 转发
    // 给 osgViewer 内置 handler，QAction 若也抢同一个键，会先把事件吃掉，
    // 导致 'S'/'Z'/'<'/'>' 等大小写或符号键永远到不了 handler。
    m_handlerMenu = m_toolsMenu->addMenu(tr("OSG &Handlers"));
    ThemeController::setThemedIcon(m_handlerMenu, QStringLiteral(":/icons/handlers.svg"));

    m_toggleStatsAction = new QAction(tr("Toggle Stats (S)"), this);
    ThemeController::setThemedIcon(m_toggleStatsAction, QStringLiteral(":/icons/handler-stats.svg"));
    m_toggleStatsAction->setStatusTip(tr("Toggle on-screen statistics display (S), Shift+S prints to console"));
    m_handlerMenu->addAction(m_toggleStatsAction);

    m_toggleHelpAction = new QAction(tr("Toggle Help (H)"), this);
    ThemeController::setThemedIcon(m_toggleHelpAction, QStringLiteral(":/icons/help.svg"));
    m_toggleHelpAction->setStatusTip(tr("Toggle on-screen help display"));
    m_handlerMenu->addAction(m_toggleHelpAction);

    m_captureScreenAction = new QAction(tr("Screen Capture (C)"), this);
    ThemeController::setThemedIcon(m_captureScreenAction, QStringLiteral(":/icons/handler-screencapture.svg"));
    m_captureScreenAction->setStatusTip(tr("Capture screenshot via OSG handler"));
    m_handlerMenu->addAction(m_captureScreenAction);

    m_handlerMenu->addSeparator();

    m_cycleThreadingAction = new QAction(tr("Cycle Threading Model (M)"), this);
    ThemeController::setThemedIcon(m_cycleThreadingAction, QStringLiteral(":/icons/handler-threading.svg"));
    m_cycleThreadingAction->setStatusTip(tr("Change OSG threading model"));
    m_handlerMenu->addAction(m_cycleThreadingAction);

    m_increaseLODAction = new QAction(tr("Increase LOD Scale (*)"), this);
    ThemeController::setThemedIcon(m_increaseLODAction, QStringLiteral(":/icons/lod-increase.svg"));
    m_increaseLODAction->setStatusTip(tr("Increase level-of-detail scale (* or +)"));
    m_handlerMenu->addAction(m_increaseLODAction);

    m_decreaseLODAction = new QAction(tr("Decrease LOD Scale (/)"), this);
    ThemeController::setThemedIcon(m_decreaseLODAction, QStringLiteral(":/icons/lod-decrease.svg"));
    m_decreaseLODAction->setStatusTip(tr("Decrease level-of-detail scale (/ or -)"));
    m_handlerMenu->addAction(m_decreaseLODAction);

    m_handlerMenu->addSeparator();

    // 相机路径动画：Z 开始/结束录制，Shift+Z 回放（录到临时目录里的 .path）
    m_recordCameraPathAction = new QAction(tr("Record Camera Path (Z)"), this);
    ThemeController::setThemedIcon(m_recordCameraPathAction, QStringLiteral(":/icons/record.svg"));
    m_recordCameraPathAction->setStatusTip(tr("Start / stop recording the camera path (saved to the temp folder)"));
    m_handlerMenu->addAction(m_recordCameraPathAction);

    m_playCameraPathAction = new QAction(tr("Play Camera Path (Shift+Z)"), this);
    ThemeController::setThemedIcon(m_playCameraPathAction, QStringLiteral(":/icons/play.svg"));
    m_playCameraPathAction->setStatusTip(tr("Play back the last recorded camera path"));
    m_handlerMenu->addAction(m_playCameraPathAction);

    // Language menu (under Help)
    m_languageMenu = new QMenu(tr("&Language"), this);
    ThemeController::setThemedIcon(m_languageMenu, QStringLiteral(":/icons/language.svg"));
    m_languageGroup = new QActionGroup(this);
    m_languageGroup->setExclusive(true);

    m_chineseAction = new QAction(tr("\u4e2d\u6587"), m_languageGroup);
    ThemeController::setThemedIcon(m_chineseAction, QStringLiteral(":/icons/lang-zh.svg"));
    m_chineseAction->setCheckable(true);
    m_languageMenu->addAction(m_chineseAction);

    m_englishAction = new QAction(tr("English"), m_languageGroup);
    ThemeController::setThemedIcon(m_englishAction, QStringLiteral(":/icons/lang-en.svg"));
    m_englishAction->setCheckable(true);
    m_languageMenu->addAction(m_englishAction);

    // Theme menu (under Help)
    m_themeMenu = new QMenu(tr("&Theme"), this);
    ThemeController::setThemedIcon(m_themeMenu, QStringLiteral(":/icons/theme.svg"));
    m_themeGroup = new QActionGroup(this);
    m_themeGroup->setExclusive(true);

    m_darkThemeAction = new QAction(tr("Dark"), m_themeGroup);
    ThemeController::setThemedIcon(m_darkThemeAction, QStringLiteral(":/icons/theme-dark.svg"));
    m_darkThemeAction->setCheckable(true);
    m_darkThemeAction->setChecked(true);
    m_darkThemeAction->setData(static_cast<int>(ThemeController::Dark));
    m_themeMenu->addAction(m_darkThemeAction);

    m_lightThemeAction = new QAction(tr("Light"), m_themeGroup);
    ThemeController::setThemedIcon(m_lightThemeAction, QStringLiteral(":/icons/light.svg"));
    m_lightThemeAction->setCheckable(true);
    m_lightThemeAction->setData(static_cast<int>(ThemeController::Light));
    m_themeMenu->addAction(m_lightThemeAction);

    m_nordThemeAction = new QAction(tr("Nord"), m_themeGroup);
    ThemeController::setThemedIcon(m_nordThemeAction, QStringLiteral(":/icons/theme-nord.svg"));
    m_nordThemeAction->setCheckable(true);
    m_nordThemeAction->setData(static_cast<int>(ThemeController::Nord));
    m_themeMenu->addAction(m_nordThemeAction);

    m_solarizedThemeAction = new QAction(tr("Solarized"), m_themeGroup);
    ThemeController::setThemedIcon(m_solarizedThemeAction, QStringLiteral(":/icons/theme-solarized.svg"));
    m_solarizedThemeAction->setCheckable(true);
    m_solarizedThemeAction->setData(static_cast<int>(ThemeController::Solarized));
    m_themeMenu->addAction(m_solarizedThemeAction);

    // Help menu
    m_helpMenu = menuBar()->addMenu(tr("&Help"));
    m_helpMenu->addMenu(m_languageMenu);
    m_helpMenu->addMenu(m_themeMenu);
    m_helpMenu->addSeparator();

    m_aboutAction = new QAction(tr("About"), this);
    ThemeController::setThemedIcon(m_aboutAction, QStringLiteral(":/icons/about.svg"));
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

    // 按任务分组：文件 → 浏览 → 视图 → 编辑 → 显示模式 → 工具
    toolBar->addAction(m_openAction);
    toolBar->addAction(m_importAction);
    toolBar->addSeparator();
    toolBar->addAction(m_prevFileAction);
    toolBar->addAction(m_nextFileAction);
    toolBar->addSeparator();
    toolBar->addAction(m_resetViewAction);

    // 标准视图 / 正交投影：工具栏上用下拉按钮，菜单项与主菜单共用同一批
    // QAction，勾选状态与快捷键天然同步，不需要额外维护。
    m_viewsToolAction = new QAction(tr("Views"), this);
    m_viewsToolAction->setObjectName(QStringLiteral("actViewsTool"));
    ThemeController::setThemedIcon(m_viewsToolAction, QStringLiteral(":/icons/camera.svg"));
    {
        auto* viewsMenu = new QMenu(this);
        viewsMenu->addActions(m_standardViewGroup->actions());
        viewsMenu->addSeparator();
        viewsMenu->addAction(m_orthographicAction);
        m_viewsToolAction->setMenu(viewsMenu);
    }
    toolBar->addAction(m_viewsToolAction);

    // 剖切：工具栏与 View 菜单共用同一 action，勾选状态跟随面板可见性
    toolBar->addAction(m_sectionPlaneAction);

    toolBar->addSeparator();
    toolBar->addAction(m_undoAction);
    toolBar->addAction(m_redoAction);
    toolBar->addSeparator();
    toolBar->addAction(m_solidAction);
    toolBar->addAction(m_wireframeAction);
    toolBar->addAction(m_pointsAction);
    toolBar->addAction(m_solidWireframeAction);

    // 测量：同样用下拉按钮承载距离/角度/面积、清除与退出
    m_measureToolAction = new QAction(tr("Measure"), this);
    m_measureToolAction->setObjectName(QStringLiteral("actMeasureTool"));
    ThemeController::setThemedIcon(m_measureToolAction, QStringLiteral(":/icons/measure-distance.svg"));
    {
        auto* measureMenu = new QMenu(this);
        measureMenu->addActions(m_measureGroup->actions());
        measureMenu->addSeparator();
        measureMenu->addAction(m_clearMeasureAction);
        measureMenu->addAction(m_exitMeasureAction);
        m_measureToolAction->setMenu(measureMenu);
    }
    toolBar->addAction(m_measureToolAction);

    toolBar->addSeparator();
    toolBar->addAction(m_renderImageAction);
    toolBar->addAction(m_screenshotAction);
    toolBar->addAction(m_fullScreenAction);
    toolBar->addSeparator();
    toolBar->addAction(m_batchConvertAction);
    toolBar->addAction(m_preProcessDock->toggleViewAction());
    toolBar->addAction(m_postProcessDock->toggleViewAction());

    // iconText 只影响工具栏按钮，菜单项仍显示完整文本；必须在按钮全部加入后
    // 设置，否则下拉按钮拿不到短标题
    updateToolBarTexts();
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

    // 新增功能：标准视图/测量下拉、出图、剖切面板
    if (m_viewsToolAction)
    {
        m_viewsToolAction->setText(tr("Views"));
        m_viewsToolAction->setIconText(tr("Views"));
        m_viewsToolAction->setToolTip(tr("Standard views and orthographic projection"));
    }
    if (m_measureToolAction)
    {
        m_measureToolAction->setText(tr("Measure"));
        m_measureToolAction->setIconText(tr("Measure"));
        m_measureToolAction->setToolTip(tr("Measure distance, angle or area"));
    }
    if (m_renderImageAction)
        m_renderImageAction->setIconText(tr("Render"));
    if (m_sectionPlaneAction)
    {
        m_sectionPlaneAction->setIconText(tr("Section"));
        m_sectionPlaneAction->setToolTip(tr("Show the section plane panel and enable clipping"));
    }
}

void MainWindow::switchLanguage()
{
    // Handled by action group
}

void MainWindow::showPreferences()
{
    PreferencesDialog dialog(this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    // 主题：走 setTheme 才能同步菜单勾选、图标着色与 3D 视口背景
    setTheme(static_cast<Theme>(dialog.theme()));

    // 撤销上限：QUndoStack 会立即按新上限裁剪历史
    m_undoStack->setUndoLimit(dialog.undoLimit());

    // 按需渲染：不用重启即可来回切换
    if (m_osgWidget)
        m_osgWidget->setOnDemandRenderingEnabled(dialog.onDemandRendering());

    // 最近文件条数：缩小上限时同步裁剪现有列表并落盘
    if (m_recent)
    {
        const int limit = qMax(0, dialog.maxRecentFiles());
        QStringList files = m_recent->files();
        if (files.size() > limit)
            files = files.mid(0, limit);
        m_recent->setFiles(files);
        m_recent->rebuildMenu();
        m_recent->save();
        if (m_welcomeWidget)
            m_welcomeWidget->setRecentFiles(files);
    }
}

void MainWindow::showAbout()
{
    QMessageBox::about(this, tr("About PicModelViewer"),
        tr("Universal 3D Model Viewer") + "\n\n" +
        tr("Version") + ": " + QCoreApplication::applicationVersion() + "\n\n" +
        tr("A universal 3D model viewer based on Qt, OSG and Assimp."));
}
