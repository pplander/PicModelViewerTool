// 窗口生命周期、布局装配与主题/图标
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
#include <QUndoView>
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
#include <osg/Vec4>

#ifdef Q_OS_WIN
#  include <windows.h>
#endif

namespace
{
#ifdef Q_OS_WIN
// 让系统标题栏跟随深/浅色主题（DWMWA_USE_IMMERSIVE_DARK_MODE）。
// 运行时加载 dwmapi，避免新增链接依赖，在旧系统上安全失败。
void applyDarkTitleBar(QWidget* widget, bool dark)
{
    using DwmSetWindowAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static DwmSetWindowAttributeFn setAttribute = []() -> DwmSetWindowAttributeFn {
        HMODULE dwmapi = ::LoadLibraryW(L"dwmapi.dll");
        if (!dwmapi)
            return nullptr;
        return reinterpret_cast<DwmSetWindowAttributeFn>(
            ::GetProcAddress(dwmapi, "DwmSetWindowAttribute"));
    }();
    if (!setAttribute)
        return;

    const HWND hwnd = reinterpret_cast<HWND>(widget->winId());
    BOOL value = dark ? TRUE : FALSE;
    // 20 = DWMWA_USE_IMMERSIVE_DARK_MODE（Win10 20H1+），19 为早期版本编号
    if (FAILED(setAttribute(hwnd, 20, &value, sizeof(value))))
        setAttribute(hwnd, 19, &value, sizeof(value));
}
#endif

// 3D 视口清屏色：与各主题窗口背景一致，避免主题与视口割裂
osg::Vec4 viewBackgroundColor(int theme)
{
    switch (theme)
    {
    case 0:  return osg::Vec4(0.118f, 0.118f, 0.180f, 1.0f); // Dark      #1e1e2e
    case 1:  return osg::Vec4(0.973f, 0.976f, 0.980f, 1.0f); // Light     #f8f9fa
    case 2:  return osg::Vec4(0.180f, 0.204f, 0.251f, 1.0f); // Nord      #2e3440
    case 3:  return osg::Vec4(0.000f, 0.169f, 0.212f, 1.0f); // Solarized #002b36
    default: return osg::Vec4(0.118f, 0.118f, 0.180f, 1.0f);
    }
}
} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
{
    setupUI();

    // 读取持久化偏好（设置键统一由 SettingsService 管理）
    m_recentFiles = SettingsService::recentFiles();
    const Theme savedTheme = static_cast<Theme>(SettingsService::theme());
    setTheme(savedTheme);

    // Set initial language
    I18nManager::Language lang = I18nManager::systemLanguage();
    I18nManager::instance().setLanguage(lang);

    // Apply initial language to menu
    if (lang == I18nManager::Chinese)
        m_chineseAction->setChecked(true);
    else
        m_englishAction->setChecked(true);

    updateRecentFiles();
}

MainWindow::~MainWindow()
{
    // 保存窗口几何、Dock 布局与偏好
    SettingsService::saveWindow(this);
    SettingsService::setRecentFiles(m_recentFiles);
    SettingsService::setTheme(static_cast<int>(m_currentTheme));
}

void MainWindow::setupUI()
{
    setWindowTitle("PicModelViewer");
    updateWindowIcon();

    // 默认尺寸以可用桌面为上限：高 DPI / 小屏上 1280x800 会超出屏幕，
    // 窗口底部被裁掉后状态栏就再也看不到了
    QSize defaultSize(1280, 800);
    QScreen* primaryScreen = QApplication::primaryScreen();
    if (primaryScreen)
    {
        const QRect available = primaryScreen->availableGeometry();
        defaultSize.setWidth(qMin(defaultSize.width(), static_cast<int>(available.width() * 0.94)));
        defaultSize.setHeight(qMin(defaultSize.height(), static_cast<int>(available.height() * 0.90)));
        resize(defaultSize);
        move(available.x() + (available.width() - defaultSize.width()) / 2,
             available.y() + (available.height() - defaultSize.height()) / 2);
    }
    else
    {
        resize(defaultSize);
    }
    setMinimumSize(880, 560);

    // Enable drag and drop
    setAcceptDrops(true);

    // Create stacked widget for welcome page + OSG view
    m_stackWidget = new QStackedWidget(this);
    setCentralWidget(m_stackWidget);

    // Create welcome page
    m_welcomeWidget = new WelcomeWidget(this);
    m_stackWidget->addWidget(m_welcomeWidget);

    // Create OSG widget
    m_osgWidget = new OSGWidget(this);
    m_stackWidget->addWidget(m_osgWidget);

    // Create image viewer (raster + image, page 2)
    m_imageViewer = new ImageViewerWidget(this);
    m_stackWidget->addWidget(m_imageViewer);

    // Create vector viewer (page 3)
    m_vectorViewer = new VectorViewerWidget(this);
    m_stackWidget->addWidget(m_vectorViewer);

    // Start on welcome page（此处 Dock 尚未创建，不能走 showPage）
    m_stackWidget->setCurrentIndex(PageWelcome);

    // 异步模型加载器（后台线程，避免加载大模型时界面卡死）
    m_asyncLoader = new AsyncModelLoader(this);

    setupMenuBar();
    setupStatusBar();
    setupDockWidgets();
    setupToolBar();
    setupConnections();

    // 恢复上次的窗口几何与 Dock 布局
    SettingsService::restoreWindow(this);

    // 显示器分辨率或缩放变化后，旧几何可能落在可视区域外（状态栏被挤出屏幕）
    screenClampToAvailable();
}

void MainWindow::screenClampToAvailable()
{
    if (isMaximized() || isFullScreen())
        return;

    QScreen* current = screen();
    if (!current)
        return;

    const QRect available = current->availableGeometry();
    if (available.contains(frameGeometry()))
        return;

    // 先缩到可用区域的 94%/90%，再居中；窗口管理器（多屏、高 DPI 缩放）
    // 自行改过的位置也在这里被拉回可视区域
    resize(qMin(width(), static_cast<int>(available.width() * 0.94)),
           qMin(height(), static_cast<int>(available.height() * 0.90)));
    const QRect frame = frameGeometry();
    move(available.x() + (available.width() - frame.width()) / 2,
         available.y() + (available.height() - frame.height()) / 2);
}

void MainWindow::setupStatusBar()
{
    m_statusLabel = new QLabel(tr("Ready"));
    m_fpsLabel = new QLabel("FPS: --");
    m_vertexLabel = new QLabel(tr("Vertices: 0"));
    m_faceLabel = new QLabel(tr("Faces: 0"));
    m_fileIndexLabel = new QLabel("");
    m_coordLabel = new QLabel(tr("X: --  Y: --  Z: --"));
    m_coordLabel->setToolTip(tr("World position under the cursor"));

    QFrame* sep1 = new QFrame;
    sep1->setFrameShape(QFrame::VLine);
    sep1->setFixedWidth(1);

    QFrame* sep2 = new QFrame;
    sep2->setFrameShape(QFrame::VLine);
    sep2->setFixedWidth(1);

    QFrame* sep3 = new QFrame;
    sep3->setFrameShape(QFrame::VLine);
    sep3->setFixedWidth(1);

    QFrame* sep4 = new QFrame;
    sep4->setFrameShape(QFrame::VLine);
    sep4->setFixedWidth(1);

    QFrame* sep5 = new QFrame;
    sep5->setFrameShape(QFrame::VLine);
    sep5->setFixedWidth(1);

    statusBar()->addWidget(m_statusLabel, 1);
    statusBar()->addWidget(sep1);
    statusBar()->addPermanentWidget(m_fileIndexLabel);
    statusBar()->addWidget(sep2);
    statusBar()->addPermanentWidget(m_vertexLabel);
    statusBar()->addWidget(sep3);
    statusBar()->addPermanentWidget(m_faceLabel);
    statusBar()->addWidget(sep4);
    statusBar()->addPermanentWidget(m_coordLabel);
    statusBar()->addWidget(sep5);
    statusBar()->addPermanentWidget(m_fpsLabel);
}

void MainWindow::updateStatsLabels()
{
    if (!m_vertexLabel || !m_faceLabel)
        return;

    switch (m_stats.kind)
    {
    case StatsSnapshot::Model:
        m_vertexLabel->setText(tr("Vertices: %1").arg(m_stats.a));
        m_faceLabel->setText(tr("Faces: %1").arg(m_stats.b));
        break;
    case StatsSnapshot::Image:
        m_vertexLabel->setText(tr("Image: %1 x %2").arg(m_stats.a).arg(m_stats.b));
        m_faceLabel->setText(m_stats.extra);
        break;
    case StatsSnapshot::Raster:
        m_vertexLabel->setText(tr("Raster: %1x%2  bands=%3")
                                   .arg(m_stats.a).arg(m_stats.b).arg(m_stats.c));
        m_faceLabel->setText(m_stats.extra);
        break;
    case StatsSnapshot::Vector:
        m_vertexLabel->setText(tr("Features: %1%2")
                                   .arg(m_stats.a)
                                   .arg(m_stats.truncated ? tr(" (truncated)") : QString()));
        m_faceLabel->setText(m_stats.extra);
        break;
    case StatsSnapshot::None:
    default:
        m_vertexLabel->setText(tr("Vertices: 0"));
        m_faceLabel->setText(tr("Faces: 0"));
        break;
    }
}

void MainWindow::setupDockWidgets()
{
    // Model Info dock
    m_modelInfoDock = new ModelInfoDock(this);
    // restoreState/saveState 依赖唯一 objectName 匹配 Dock；未命名的 Dock 会
    // 全部落到同一个空键上，恢复时互相覆盖甚至把已删除控件留在布局里
    // （启动时布局激活访问已释放对象 → 0xC0000005）。所有 Dock 必须唯一命名。
    m_modelInfoDock->setObjectName(QStringLiteral("modelInfoDock"));
    m_modelInfoDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    m_modelInfoDock->setWindowIcon(QIcon(":/icons/model-info.svg"));
    addDockWidget(Qt::RightDockWidgetArea, m_modelInfoDock);
    m_panelsMenu->addAction(m_modelInfoDock->toggleViewAction());

    // Scene Tree dock
    m_sceneTreeDock = new SceneTreeDock(this);
    m_sceneTreeDock->setObjectName(QStringLiteral("sceneTreeDock"));
    m_sceneTreeDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    m_sceneTreeDock->setWindowIcon(QIcon(":/icons/scene-tree.svg"));
    addDockWidget(Qt::LeftDockWidgetArea, m_sceneTreeDock);
    m_panelsMenu->addAction(m_sceneTreeDock->toggleViewAction());

    // Node Editor dock - tabify with Model Info
    m_nodeEditorDock = new NodeEditorDock(m_osgWidget, m_undoStack, this);
    m_nodeEditorDock->setObjectName(QStringLiteral("nodeEditorDock"));
    m_nodeEditorDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    tabifyDockWidget(m_modelInfoDock, m_nodeEditorDock);
    m_panelsMenu->addAction(m_nodeEditorDock->toggleViewAction());

    // Pre-Process Effects dock - tabify with Node Editor
    m_preProcessDock = new PreProcessDock(m_osgWidget->preProcessManager(), m_osgWidget, this);
    m_preProcessDock->setObjectName(QStringLiteral("preProcessDock"));
    m_preProcessDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    m_preProcessDock->setWindowIcon(QIcon(":/icons/pre-process.svg"));
    tabifyDockWidget(m_nodeEditorDock, m_preProcessDock);
    {
        QAction* act = m_preProcessDock->toggleViewAction();
        act->setIcon(QIcon(":/icons/pre-process.svg"));
        m_panelsMenu->addAction(act);
    }

    // Post-Process Filters dock - tabify with Pre-Process Effects
    m_postProcessDock = new PostProcessDock(m_osgWidget->postProcessManager(), m_osgWidget, this);
    m_postProcessDock->setObjectName(QStringLiteral("postProcessDock"));
    m_postProcessDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    m_postProcessDock->setWindowIcon(QIcon(":/icons/post-process.svg"));
    tabifyDockWidget(m_preProcessDock, m_postProcessDock);
    {
        QAction* act = m_postProcessDock->toggleViewAction();
        act->setIcon(QIcon(":/icons/post-process.svg"));
        m_panelsMenu->addAction(act);
    }

    // Edit history dock - tabify with Scene Tree
    m_historyDock = new QDockWidget(tr("History"), this);
    m_historyDock->setObjectName(QStringLiteral("historyDock"));
    m_historyDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    m_historyDock->setWindowIcon(QIcon(":/icons/history.svg"));
    m_historyDock->setWidget(new QUndoView(m_undoStack, m_historyDock));
    addDockWidget(Qt::LeftDockWidgetArea, m_historyDock);
    tabifyDockWidget(m_sceneTreeDock, m_historyDock);
    m_panelsMenu->addAction(m_historyDock->toggleViewAction());

    m_modelInfoDock->raise();
}

void MainWindow::finishLoad(const QString& filePath)
{
    m_loading = false;
    m_pendingFilePath.clear();
    m_silentLoad = false;
    updateFileNavState();

    if (filePath.isEmpty())
        return;

    scanDirectoryFiles(filePath);
    addToRecentFiles(filePath);
}

void MainWindow::showPage(PageIndex page)
{
    m_stackWidget->setCurrentIndex(static_cast<int>(page));
    clearOtherViewers(page);

    // 三维视图的键盘操作（Esc/Home/1-4/w/l/t/b/z/Z/...）要求控件持有焦点；
    // 加载完成切到模型页后主动把焦点交给它，用户不必先点一下 3D 区域。
    if (page == PageModel && m_osgWidget)
        m_osgWidget->setFocus(Qt::OtherFocusReason);
}

void MainWindow::clearOtherViewers(PageIndex keep)
{
    if (keep != PageModel)
    {
        m_osgWidget->clearSelection();
        m_osgWidget->setSceneData(nullptr);
        m_nodeEditorDock->setNode(nullptr);
        m_modelInfoDock->clearInfo();
        m_sceneTreeDock->clearTree();
    }

    if (keep != PageImage && m_imageViewer)
        m_imageViewer->clearImage();

    if (keep != PageVector)
    {
        if (m_vectorViewer)
            m_vectorViewer->clearData();
        m_currentVectorData.reset();
    }
}

void MainWindow::loadStyleSheet(const QString& path)
{
    QFile file(path);
    if (file.open(QFile::ReadOnly | QFile::Text))
    {
        QString styleSheet = QString::fromUtf8(file.readAll());
        qApp->setStyleSheet(styleSheet);
        file.close();
    }
}

QString MainWindow::themeStyleSheetPath(Theme theme) const
{
    switch (theme)
    {
    case Dark:      return ":/style/dark.qss";
    case Light:     return ":/style/light.qss";
    case Nord:      return ":/style/nord.qss";
    case Solarized: return ":/style/solarized.qss";
    default:        return ":/style/dark.qss";
    }
}

QString MainWindow::themeName(Theme theme) const
{
    switch (theme)
    {
    case Dark:      return tr("Dark");
    case Light:     return tr("Light");
    case Nord:      return tr("Nord");
    case Solarized: return tr("Solarized");
    default:        return tr("Dark");
    }
}

void MainWindow::setTheme(Theme theme)
{
    m_currentTheme = theme;
    loadStyleSheet(themeStyleSheetPath(theme));
    updateWindowIcon();
    applyWindowChrome();

    // 3D 视口背景与当前主题保持一致
    if (m_osgWidget)
        m_osgWidget->setBackgroundColor(viewBackgroundColor(static_cast<int>(theme)));

    // Update checked action
    QList<QAction*> actions = m_themeGroup->actions();
    for (QAction* action : actions)
    {
        if (action->data().toInt() == static_cast<int>(theme))
        {
            action->setChecked(true);
            break;
        }
    }

    m_statusLabel->setText(tr("Theme: %1").arg(themeName(theme)));
}

QString MainWindow::themeAccentColor(Theme theme) const
{
    switch (theme)
    {
    case Dark:      return "#89b4fa";
    case Light:     return "#4dabf7";
    case Nord:      return "#88c0d0";
    case Solarized: return "#268bd2";
    default:        return "#89b4fa";
    }
}

void MainWindow::updateWindowIcon()
{
    // Load the SVG template from resources
    QFile svgFile(":/icons/app-icon.svg");
    if (!svgFile.open(QIODevice::ReadOnly | QIODevice::Text))
        return;

    QString svgContent = QString::fromUtf8(svgFile.readAll());
    svgFile.close();

    // Replace the color placeholder with the current theme accent color
    QString accentColor = themeAccentColor(m_currentTheme);
    svgContent.replace("__THEME_COLOR__", accentColor);

    // Render SVG to pixmap at multiple sizes for a crisp icon
    QSvgRenderer renderer(svgContent.toUtf8());
    if (!renderer.isValid())
        return;

    QPixmap basePixmap(256, 256);
    basePixmap.fill(Qt::transparent);
    QPainter painter(&basePixmap);
    renderer.render(&painter);
    painter.end();

    QIcon icon;
    icon.addPixmap(basePixmap.scaled(16, 16, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    icon.addPixmap(basePixmap.scaled(24, 24, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    icon.addPixmap(basePixmap.scaled(32, 32, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    icon.addPixmap(basePixmap.scaled(48, 48, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    icon.addPixmap(basePixmap.scaled(64, 64, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    icon.addPixmap(basePixmap.scaled(128, 128, Qt::IgnoreAspectRatio, Qt::SmoothTransformation));
    icon.addPixmap(basePixmap);

    setWindowIcon(icon);
}

void MainWindow::applyWindowChrome()
{
#ifdef Q_OS_WIN
    // Light 主题保持系统浅色标题栏，其余主题使用沉浸式深色标题栏
    applyDarkTitleBar(this, m_currentTheme != Light);
#endif
}

void MainWindow::showEvent(QShowEvent* event)
{
    QMainWindow::showEvent(event);
    // DWM 属性在窗口真正显示后设置才稳定生效（覆盖首次启动与主题切换后的重新显示）
    applyWindowChrome();

    // 首次显示后再校正一次：窗口管理器会按自己的规则重定位/缩放窗口，
    // 落在屏幕外的部分会让底部状态栏永远看不见
    if (!m_screenClamped)
    {
        m_screenClamped = true;
        screenClampToAvailable();
    }
}
