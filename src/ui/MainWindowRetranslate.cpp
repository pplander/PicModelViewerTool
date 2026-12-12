// 语言切换后的界面文本重译：菜单项、工具栏短标题、状态栏与停靠面板。
// 与 MainWindowMenu.cpp（菜单/工具栏构建）分开，两边各自只依赖实际用到的头。
#include "ui/MainWindow.h"

#include "render/OSGWidget.h"
#include "ui/RecentFiles.h"
#include "ui/RenderOptionsBinder.h"
#include "ui/WelcomeWidget.h"

#include <QAction>
#include <QDockWidget>
#include <QEvent>
#include <QFileInfo>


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
        if (m_preferencesAction) {
            m_preferencesAction->setText(tr("Preferences..."));
            m_preferencesAction->setStatusTip(tr("Configure theme, undo steps, recent files and logging"));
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

        // 相机操纵器子菜单
        m_cameraManipulatorMenu->setTitle(tr("Camera Manipulator"));
        m_trackballManipulatorAction->setText(tr("Trackball"));
        m_flightManipulatorAction->setText(tr("Flight"));
        m_driveManipulatorAction->setText(tr("Drive"));
        m_terrainManipulatorAction->setText(tr("Terrain"));

        // 渲染开关子菜单（标题与各项文本由绑定对象统一重译）
        if (m_renderOptions)
            m_renderOptions->retranslate();


        m_recentFilesMenu->setTitle(tr("&Recent Files"));
        m_clearRecentAction->setText(tr("Clear Recent"));
        m_displayModeMenu->setTitle(tr("Display Mode"));

        m_solidAction->setText(tr("Solid"));
        m_wireframeAction->setText(tr("Wireframe"));
        m_pointsAction->setText(tr("Points"));
        m_solidWireframeAction->setText(tr("Solid + Wireframe"));
        m_cycleDisplayModeAction->setText(tr("Cycle Display Mode (W)"));
        m_cycleDisplayModeAction->setStatusTip(tr("Cycle Solid / Wireframe / Points with the W key in the 3D view"));

        // 标准视图 / 正交投影 / 测量 / 出图
        m_standardViewMenu->setTitle(tr("Standard Views"));
        for (QAction* action : m_standardViewGroup->actions())
        {
            switch (static_cast<OSGWidget::StandardView>(action->data().toInt()))
            {
            case OSGWidget::BackView:      action->setText(tr("Back"));      break;
            case OSGWidget::LeftView:      action->setText(tr("Left"));      break;
            case OSGWidget::RightView:     action->setText(tr("Right"));     break;
            case OSGWidget::TopView:       action->setText(tr("Top"));       break;
            case OSGWidget::BottomView:    action->setText(tr("Bottom"));    break;
            case OSGWidget::IsometricView: action->setText(tr("Isometric")); break;
            case OSGWidget::FrontView:
            default:                       action->setText(tr("Front"));     break;
            }
        }

        m_orthographicAction->setText(tr("Orthographic Projection"));
        m_orthographicAction->setStatusTip(tr("Switch the camera between perspective and orthographic projection"));

        m_renderImageAction->setText(tr("Render Image..."));
        m_renderImageAction->setStatusTip(tr("Render the current view to an image at a fixed resolution (no UI elements)"));

        // 剖切面显式入口（文本与面板标题一致，避免菜单与 Dock 标题分裂）
        if (m_sectionPlaneAction) {
            m_sectionPlaneAction->setText(tr("Section Plane"));
            m_sectionPlaneAction->setStatusTip(tr("Show the section plane panel and enable clipping"));
        }

        m_measureMenu->setTitle(tr("Measure"));
        for (QAction* action : m_measureGroup->actions())
        {
            switch (static_cast<OSGWidget::MeasureMode>(action->data().toInt()))
            {
            case OSGWidget::MeasureAngle: action->setText(tr("Angle")); break;
            case OSGWidget::MeasureArea:  action->setText(tr("Area"));  break;
            case OSGWidget::MeasureDistance:
            default:                      action->setText(tr("Distance")); break;
            }
        }
        m_clearMeasureAction->setText(tr("Clear Measurements"));
        m_clearMeasureAction->setStatusTip(tr("Remove all measurement results"));
        m_exitMeasureAction->setText(tr("Exit Measure (Esc)"));
        m_exitMeasureAction->setStatusTip(tr("Stop measuring and restore normal mouse navigation"));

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
        if (m_recent)
            m_recent->rebuildMenu();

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
