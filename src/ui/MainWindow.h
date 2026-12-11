#pragma once

#include <QMainWindow>
#include <QMenuBar>
#include <QToolBar>
#include <QStatusBar>
#include <QLabel>
#include <QAction>
#include <QActionGroup>
#include <QStackedWidget>
#include <QDockWidget>
#include <QUndoStack>

#include <osg/ref_ptr>
#include <osg/Node>

#include <memory>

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
    void closeModel();

    // File type dispatch helpers
    static QStringList imageExtensions();
    static QStringList allSupportedExtensions();
    static QString     allSupportedFilter();
    static bool isImageExt (const QString& ext);
    static bool isRasterExt(const QString& ext);
    static bool isVectorExt(const QString& ext);
    static bool isModelExt (const QString& ext);

    // 拖放：从拖拽数据里取第一个受支持的本地文件（无则返回空 = 忽略本次拖放）
    static QString firstDroppedFile(const QMimeData* mimeData);

    void doLoadModel (const QString& filePath);
    bool doLoadImage (const QString& filePath);
    bool doLoadRaster(const QString& filePath);
    bool doLoadVector(const QString& filePath);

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
    void updateWindowIcon();
    void applyWindowChrome();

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

    // Owned vector data for the current vector page (kept alive while displayed)
    std::unique_ptr<GdalVectorData> m_currentVectorData;

    // Dock widgets
    ModelInfoDock* m_modelInfoDock = nullptr;
    SceneTreeDock* m_sceneTreeDock = nullptr;
    NodeEditorDock* m_nodeEditorDock = nullptr;
    PreProcessDock* m_preProcessDock = nullptr;
    PostProcessDock* m_postProcessDock = nullptr;
    QDockWidget* m_historyDock = nullptr;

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
    QMenu* m_panelsMenu = nullptr;
    QMenu* m_themeMenu = nullptr;
    QMenu* m_handlerMenu = nullptr;

    // Actions
    QAction* m_openAction = nullptr;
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
    QAction* m_toggleFullscreenAction = nullptr;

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
    static const int MAX_RECENT_FILES = 10;

    // File navigation state
    QStringList m_dirFiles;       // model files in current directory
    int m_currentFileIndex = -1;  // index in m_dirFiles
    Theme m_currentTheme = Dark;
    bool m_silentLoad = false;
    bool m_loading = false;          // 任一类型加载进行中
    bool m_screenClamped = false;    // 首次显示后已校正好窗口位置与尺寸
    QString m_pendingFilePath;       // 正在异步加载的文件
};
