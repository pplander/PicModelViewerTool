#pragma once

#include <QMainWindow>
#include <QMenuBar>
#include <QToolBar>
#include <QStatusBar>
#include <QLabel>
#include <QAction>
#include <QActionGroup>
#include <QSet>
#include <QStackedWidget>
#include <QDockWidget>
#include <QUndoStack>

#include <osg/ref_ptr>
#include <osg/Node>

#include <memory>

#include "loader/AsyncGdalLoader.h"
#include "loader/ModelLoader.h"   // ModelLoadResult（异步加载结果）
#include "ui/LoadCoordinator.h"
#include "ui/ThemeController.h"

class OSGWidget;
class AsyncModelLoader;
class ModelInfoDock;
class SceneTreeDock;
class NodeEditorDock;
class WelcomeWidget;
class PreProcessDock;
class PostProcessDock;
class SectionDock;
class ImageViewerWidget;
class VectorViewerWidget;
class RecentFiles;
class RenderOptionsBinder;
class QMimeData;
struct GdalVectorData;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    // 主题枚举统一由 ThemeController 提供，避免两处定义逐渐不同步
    using Theme = ThemeController::Theme;

    // 中央堆叠页索引（避免散落的 setCurrentIndex(0/1/2/3) 魔法数字）
    enum PageIndex
    {
        PageWelcome = 0,
        PageModel,
        PageImage,
        PageVector
    };

    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    void loadModel(const QString& filePath);

    // 打开数据：先清空现有视图再加载。可多选：模型 / 矢量可多个，
    // 图片与栅格只取第一张（同一时刻只能显示一张）。
    void openFiles(const QStringList& filePaths);
    // 导入数据：把模型 / 矢量追加到当前视图，不提供图片导入。
    // 当前在矢量页 → 追加矢量，否则追加模型；其余类别直接忽略。
    void importFiles(const QStringList& filePaths);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void changeEvent(QEvent* event) override;
    void showEvent(QShowEvent* event) override;

private:
    void setupUI();
    void setupMenuBar();
    void setupToolBar();
    void updateToolBarTexts();
    void setupStatusBar();
    void setupDockWidgets();
    void setupConnections();

    void openFile();
    void importData();
    void closeModel();

    // 拖放：从拖拽数据里收集全部受支持的本地文件（无则忽略本次拖放）
    static QStringList droppedFiles(const QMimeData* mimeData);
    // 去重并转为绝对路径；不过滤扩展名（“所有文件”过滤器的选择会尝试当模型打开）
    static QStringList normalizeFiles(const QStringList& filePaths);

    bool doLoadImage (const QString& filePath);

    // 栅格：GDAL 读取放到后台线程，结果到达后再应用
    void requestRasterLoad(const QString& filePath);
    void applyRasterResult(const RasterLoadResult& result);
    void onRasterReady(const RasterLoadResult& result);

    // 打开 / 导入的统一入口：按类别分组后交给对应的批次
    void loadFiles(const QStringList& filePaths, bool append);
    void loadModelBatch(const QStringList& paths, bool append);
    void loadVectorBatch(const QStringList& paths, bool append);
    // 矢量结果逐个到达时合并，最后一个结果才做界面收尾
    void onVectorReady(const VectorLoadResult& result);
    void finishVectorBatch();
    // 最后一个模型结果到达后统一收尾（取景 / 切页 / 统计 / 导航）
    void finishModelBatch();
    void resetLoadBatch();
    // 把“被忽略的文件数”附加到状态栏当前文本后
    void appendSkippedNotice();

    // 一次加载结束后的公共收尾（重置状态、刷新导航与最近文件）
    void finishLoad(const QString& filePath);

    // 异步模型加载完成后的界面应用（主线程）
    void applyModelResult(const ModelLoadResult& result);
    void onModelLoadFinished(const ModelLoadResult& result);

    // 切换到指定页面，并统一清理其他视图的残留内容
    void showPage(PageIndex page);
    void clearOtherViewers(PageIndex keep);
    void takeScreenshot();
    void exportScene();
    // 离屏出图：固定像素尺寸、无界面元素（正交/白底/透明可选）
    void renderSceneImage();
    void toggleFullScreen();
    // 以窗口中心为基准按 10% 步长缩放主窗口（< / > 键）
    void scaleWindowSize(bool enlarge);
    void batchConvert();
    void switchLanguage();
    void showAbout();
    // 偏好设置：对话框写回 SettingsService，这里负责立即生效的部分
    void showPreferences();

    void prevFile();
    void nextFile();
    void updateFileNavState();
    void scanDirectoryFiles(const QString& filePath);

    void setTheme(Theme theme);
    QString themeName(Theme theme) const;
    // 状态栏两个统计标签按 m_stats 语义重建（加载时写入，语言切换时重译）
    void updateStatsLabels();

    void retranslateUI();

    // 把窗口收进当前屏幕的可用区域（窗口几何恢复后调用）
    void screenClampToAvailable();

    // Widgets
    QStackedWidget* m_stackWidget = nullptr;
    WelcomeWidget* m_welcomeWidget = nullptr;
    OSGWidget* m_osgWidget = nullptr;
    ImageViewerWidget* m_imageViewer = nullptr;
    VectorViewerWidget* m_vectorViewer = nullptr;
    AsyncModelLoader* m_asyncLoader = nullptr;
    AsyncGdalLoader*  m_asyncGdalLoader = nullptr;

    // Owned vector data for the current vector page (kept alive while displayed)
    std::unique_ptr<GdalVectorData> m_currentVectorData;

    // Dock widgets
    ModelInfoDock* m_modelInfoDock = nullptr;
    SceneTreeDock* m_sceneTreeDock = nullptr;
    NodeEditorDock* m_nodeEditorDock = nullptr;
    PreProcessDock* m_preProcessDock = nullptr;
    PostProcessDock* m_postProcessDock = nullptr;
    SectionDock* m_sectionDock = nullptr;
    QDockWidget* m_historyDock = nullptr;
    QLabel* m_historyEmpty = nullptr;   // 撤销栈为空时的占位提示
    QLabel* m_historyEmptyIcon = nullptr; // 空状态图标（随主题刷新）

    // Undo system
    QUndoStack* m_undoStack = nullptr;

    // Menu
    QMenu* m_fileMenu = nullptr;
    QMenu* m_editMenu = nullptr;
    QMenu* m_viewMenu = nullptr;
    QMenu* m_toolsMenu = nullptr;
    QMenu* m_languageMenu = nullptr;
    QMenu* m_helpMenu = nullptr;
    QMenu* m_recentFilesMenu = nullptr;
    QMenu* m_displayModeMenu = nullptr;
    QMenu* m_cameraManipulatorMenu = nullptr;
    QMenu* m_panelsMenu = nullptr;
    QMenu* m_themeMenu = nullptr;
    QMenu* m_handlerMenu = nullptr;
    QMenu* m_standardViewMenu = nullptr;
    QMenu* m_measureMenu = nullptr;

    // Actions
    QAction* m_openAction = nullptr;
    QAction* m_importAction = nullptr;
    QAction* m_closeAction = nullptr;
    QAction* m_exitAction = nullptr;
    QAction* m_undoAction = nullptr;
    QAction* m_redoAction = nullptr;
    QAction* m_deleteNodeAction = nullptr;
    QAction* m_hideNodeAction = nullptr;
    QAction* m_duplicateNodeAction = nullptr;
    QAction* m_resetViewAction = nullptr;
    QAction* m_fitViewAction = nullptr;
    QAction* m_fullScreenAction = nullptr;
    QAction* m_screenshotAction = nullptr;
    QAction* m_exportSceneAction = nullptr;
    QAction* m_batchConvertAction = nullptr;
    QAction* m_preferencesAction = nullptr;
    QAction* m_aboutAction = nullptr;
    QAction* m_clearRecentAction = nullptr;
    QAction* m_prevFileAction = nullptr;
    QAction* m_nextFileAction = nullptr;

    // OSG Handler actions
    QAction* m_toggleStatsAction = nullptr;
    QAction* m_toggleHelpAction = nullptr;
    QAction* m_captureScreenAction = nullptr;
    QAction* m_cycleThreadingAction = nullptr;
    QAction* m_increaseLODAction = nullptr;
    QAction* m_decreaseLODAction = nullptr;
    QAction* m_recordCameraPathAction = nullptr;
    QAction* m_playCameraPathAction = nullptr;

    // 渲染开关（键盘 w/l/t/b/e 与菜单共用同一套状态）
    // 光照 / 贴图 / 双面 / 离屏帧缓冲四项由 RenderOptionsBinder 创建并双向绑定
    QAction* m_cycleDisplayModeAction = nullptr;

    // 相机操纵器（1 轨迹球 / 2 Flight / 3 Drive / 4 Terrain）
    QActionGroup* m_manipulatorGroup = nullptr;
    QAction* m_trackballManipulatorAction = nullptr;
    QAction* m_flightManipulatorAction = nullptr;
    QAction* m_driveManipulatorAction = nullptr;
    QAction* m_terrainManipulatorAction = nullptr;

    QActionGroup* m_displayModeGroup = nullptr;
    QAction* m_solidAction = nullptr;
    QAction* m_wireframeAction = nullptr;
    QAction* m_pointsAction = nullptr;
    QAction* m_solidWireframeAction = nullptr;

    // 标准视图（前/后/左/右/顶/底/等轴测）与正交投影开关
    QActionGroup* m_standardViewGroup = nullptr;
    QAction* m_orthographicAction = nullptr;

    // 测量工具（距离/角度/面积）与出图入口
    QActionGroup* m_measureGroup = nullptr;
    QAction* m_clearMeasureAction = nullptr;
    QAction* m_exitMeasureAction = nullptr;
    QAction* m_renderImageAction = nullptr;

    // 剖切面显式入口：View 菜单与工具栏共用。与 sectionDock 的
    // toggleViewAction 不同，触发时会把被其他标签页盖住的面板提到最前
    QAction* m_sectionPlaneAction = nullptr;

    // 工具栏上的下拉按钮：标准视图 / 测量（菜单项复用主菜单的同一批 QAction）
    QAction* m_viewsToolAction = nullptr;
    QAction* m_measureToolAction = nullptr;

    QActionGroup* m_languageGroup = nullptr;
    QAction* m_chineseAction = nullptr;
    QAction* m_englishAction = nullptr;

    QActionGroup* m_themeGroup = nullptr;
    QAction* m_darkThemeAction = nullptr;
    QAction* m_lightThemeAction = nullptr;
    QAction* m_nordThemeAction = nullptr;
    QAction* m_solarizedThemeAction = nullptr;

    // Status bar labels
    QLabel* m_fpsLabel = nullptr;
    QLabel* m_vertexLabel = nullptr;
    QLabel* m_faceLabel = nullptr;
    QLabel* m_statusLabel = nullptr;
    QLabel* m_fileIndexLabel = nullptr;
    QLabel* m_coordLabel = nullptr;

    // 统计标签的语义缓存：标签文本带 tr() 且在加载时写入，语言切换时
    // 无法从控件反推语义，只能缓存数值后按新语言重新生成
    struct StatsSnapshot
    {
        enum Kind { None, Model, Image, Raster, Vector };
        Kind kind = None;
        int a = 0;              // 顶点数 / 宽 / 要素数
        int b = 0;              // 面数 / 高
        int c = 0;              // 波段数
        bool truncated = false; // 矢量要素是否被截断显示
        QString extra;          // 第二标签补充文本（数据类型/几何类型）
    };
    StatsSnapshot m_stats;

    // State
    QString m_currentFilePath;

    // 一次打开/导入的批次状态（计数、主文件、错误与场景写入进度）
    LoadCoordinator m_load;

    // 矢量批量加载：多文件要素在回调里合并（合并完成才一次性刷新界面）
    struct VectorBatch
    {
        bool active = false;
        int  remaining = 0;
        std::unique_ptr<GdalVectorData> merged;
        QSet<QString> crsSeen;
    };
    VectorBatch m_vectorBatch;

    // 协作对象：主题、最近文件、渲染开关与加载批次
    ThemeController* m_themeController = nullptr;
    RecentFiles* m_recent = nullptr;
    RenderOptionsBinder* m_renderOptions = nullptr;

    // File navigation state
    QStringList m_dirFiles;       // model files in current directory
    int m_currentFileIndex = -1;  // index in m_dirFiles
    Theme m_currentTheme = ThemeController::Dark;
    bool m_silentLoad = false;
    bool m_loading = false;          // 任一类型加载进行中
    bool m_screenClamped = false;    // 首次显示后已校正好窗口位置与尺寸
    QString m_pendingFilePath;       // 正在异步加载的文件
};
