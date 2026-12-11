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

class OSGWidget;
class AsyncModelLoader;
class ModelInfoDock;
class SceneTreeDock;
class NodeEditorDock;
class WelcomeWidget;
class PreProcessDock;
class PostProcessDock;
class ImageViewerWidget;
class VectorViewerWidget;
class QMimeData;
struct GdalVectorData;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    enum Theme
    {
        Dark = 0,
        Light,
        Nord,
        Solarized
    };
    Q_ENUM(Theme)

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

    // File type dispatch helpers
    static QStringList imageExtensions();
    static QStringList allSupportedExtensions();
    static QString     allSupportedFilter();
    static bool isImageExt (const QString& ext);
    static bool isRasterExt(const QString& ext);
    static bool isVectorExt(const QString& ext);
    static bool isModelExt (const QString& ext);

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
    void toggleFullScreen();
    // 以窗口中心为基准按 10% 步长缩放主窗口（< / > 键）
    void scaleWindowSize(bool enlarge);
    void batchConvert();
    void switchLanguage();
    void showAbout();

    void prevFile();
    void nextFile();
    void updateFileNavState();
    void scanDirectoryFiles(const QString& filePath);

    void setTheme(Theme theme);
    void loadStyleSheet(const QString& path);
    QString themeStyleSheetPath(Theme theme) const;
    QString themeName(Theme theme) const;
    QString themeAccentColor(Theme theme) const;
    QString themeIconColor(Theme theme) const;
    void updateWindowIcon();
    void applyWindowChrome();

    // 主题化图标：记录资源路径后可按主题重着色，切换主题时统一刷新
    void setThemedIcon(QAction* action, const QString& resourcePath);
    void setThemedIcon(QMenu* menu, const QString& resourcePath);
    void setThemedIcon(QDockWidget* dock, const QString& resourcePath);
    void refreshThemedIcons();

    void updateRecentFiles();
    void addToRecentFiles(const QString& filePath);
    void clearRecentFiles();
    void openRecentFile();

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
    QMenu* m_renderOptionsMenu = nullptr;
    QMenu* m_panelsMenu = nullptr;
    QMenu* m_themeMenu = nullptr;
    QMenu* m_handlerMenu = nullptr;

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
    QAction* m_cycleDisplayModeAction = nullptr;
    QAction* m_lightingAction = nullptr;
    QAction* m_texturesAction = nullptr;
    QAction* m_backfaceAction = nullptr;
    QAction* m_offscreenFramebufferAction = nullptr;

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
    QStringList m_recentFiles;
    QString m_currentFilePath;

    // 批量加载状态：一次打开/导入的多个模型结果逐个到达，
    // 最后一个结果（finished == total）才做界面收尾
    struct LoadBatch
    {
        bool    active = false;
        bool    append = false;      // 导入：追加到现有场景
        bool    silent = false;      // 静默加载（prev/next，不弹窗）
        bool    navigate = true;     // 是否更新目录导航与最近文件
        bool    sceneReady = false;  // 已有结果写入过场景
        int     total = 0;
        int     finished = 0;
        int     loaded = 0;
        int     failed = 0;
        int     skipped = 0;         // 类别不符 / 导入不支持而被忽略的文件数
        int     vertexCount = 0;
        int     faceCount = 0;
        qint64  fileSize = 0;
        QString primaryPath;         // 第一个成功加载的文件
        QString firstError;
        ModelInfo primaryInfo;
    };
    LoadBatch m_batch;

    // 矢量批量加载：多文件要素在回调里合并（合并完成才一次性刷新界面）
    struct VectorBatch
    {
        bool active = false;
        int  remaining = 0;
        std::unique_ptr<GdalVectorData> merged;
        QSet<QString> crsSeen;
    };
    VectorBatch m_vectorBatch;

    // File navigation state
    QStringList m_dirFiles;       // model files in current directory
    int m_currentFileIndex = -1;  // index in m_dirFiles
    Theme m_currentTheme = Dark;
    bool m_silentLoad = false;
    bool m_loading = false;          // 任一类型加载进行中
    bool m_screenClamped = false;    // 首次显示后已校正好窗口位置与尺寸
    QString m_pendingFilePath;       // 正在异步加载的文件
};
