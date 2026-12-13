// 主窗口测试：菜单与图标、主题与翻译、停靠面板布局还原、打开/导入
// 多文件、场景导出与键盘菜单同步。
//
// 由 tst_features.cpp 按模块拆分而来：公共夹具见 FeatureTestBase.h，
// 事件注入与几何构造工具见 FeatureTestSupport.h。
#include "FeatureTestBase.h"

#include <QCheckBox>
#include <QComboBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QTabBar>
#include <QToolBar>

#include "core/SettingsService.h"
#include "ui/ModelInfoDock.h"
#include "ui/PreferencesDialog.h"
#include "ui/ThemeController.h"

class MainWindowFeatureTest : public FeatureTestBase
{
    Q_OBJECT

private slots:
    void initTestCase() { initFixture(); }
    void cleanupTestCase() { cleanupFixture(); }

    void materialToggleInMainWindow();
    void materialToggleAfterTreeSelection();
    void welcomePageDropOpensFile();
    void exportSceneRoundTrip();
    void themesAndTranslations();
    void mainWindowDockLayoutRestore();
    void languageSwitchRetranslatesUi();
    void infoDockRebuildAfterLanguageSwitch();
    void menuItemsHaveIcons();
    void toolBarHostsNewFeatureActions();
    void mainWindowKeyboardMenuSync();
    void openMultipleModels();
    void importModelsAppends();
    void openMultipleVectorsMerges();
    void openImagesKeepsFirst();
    void preferencesDialogRoundTrip();
    void sceneTreeTabIsDefaultAndEscDoesNotQuit();
    void appIconRendersCurrentTheme();
};

// 回归：真实主窗口内切换“启用材质”不得引发栈溢出。
// 面板单独放在测试里正常，但接到 MainWindow 的撤销/场景树回路后
// 切换材质会直接崩溃（0xC00000FD），此用例覆盖这条真实链路。
void MainWindowFeatureTest::materialToggleInMainWindow()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* widget = w.findChild<OSGWidget*>();
    auto* dock = w.findChild<NodeEditorDock*>();
    QVERIFY(widget && dock);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(true, true, true);
    root->addChild(cube.get());
    widget->setSceneData(root.get());
    dock->setNode(cube.get());

    auto* chk = dock->findChild<QCheckBox*>(QStringLiteral("chkMaterialEnabled"));
    QVERIFY(chk);

    chk->setChecked(true);
    QTest::qWait(600);
    osg::StateSet* ss = cube->getStateSet();
    QVERIFY2(ss != nullptr, "启用材质后节点仍无 StateSet");
    QVERIFY2(ss->getAttribute(osg::StateAttribute::MATERIAL) != nullptr,
             "启用材质后 StateSet 中没有 Material");

    chk->setChecked(false);
    QTest::qWait(600);
    QVERIFY2(cube->getStateSet() == nullptr ||
                 cube->getStateSet()->getAttribute(osg::StateAttribute::MATERIAL) == nullptr,
             "关闭材质后 Material 仍存在");

    dock->setNode(nullptr);
    QSettings::setDefaultFormat(savedFormat);
}

// 回归：场景树已选中节点后再切换“启用材质”。
// 提交材质编辑会 push 撤销命令 -> MainWindow 刷新场景树 -> 恢复选中触发
// currentChanged -> 再次 setNode() -> flushPendingEdits() 重入提交；
// 当快照与当前状态不相等（例如节点原本没有 StateSet）时每次重入都会
// 再 push 一条命令，形成直到栈溢出的无限递归。
void MainWindowFeatureTest::materialToggleAfterTreeSelection()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* widget = w.findChild<OSGWidget*>();
    auto* dock = w.findChild<NodeEditorDock*>();
    auto* treeDock = w.findChild<SceneTreeDock*>();
    auto* stack = w.findChild<QUndoStack*>();
    QVERIFY(widget && dock && treeDock && stack);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(true); // 无 StateSet，模拟真实导入模型
    root->addChild(cube.get());
    widget->setSceneData(root.get());

    // 走真实链路：场景树选中 -> nodeSelected -> 编辑器 setNode
    treeDock->updateTree(root.get());
    treeDock->selectNode(cube.get());
    QCOMPARE(dock->getCurrentNode(), cube.get());

    auto* chk = dock->findChild<QCheckBox*>(QStringLiteral("chkMaterialEnabled"));
    QVERIFY(chk);

    chk->setChecked(true);
    QTest::qWait(900); // 等 300ms 实时预览防抖提交
    QVERIFY2(stack->count() == 1,
             qPrintable(QStringLiteral("启用材质应只产生 1 条撤销记录，实际 %1")
                            .arg(stack->count())));
    QVERIFY(cube->getStateSet() != nullptr);
    QVERIFY(cube->getStateSet()->getAttribute(osg::StateAttribute::MATERIAL) != nullptr);

    chk->setChecked(false);
    QTest::qWait(900);
    QVERIFY2(stack->count() == 2,
             qPrintable(QStringLiteral("关闭材质应再产生 1 条撤销记录，实际 %1")
                            .arg(stack->count())));

    dock->setNode(nullptr);
    QSettings::setDefaultFormat(savedFormat);
}

// 启动页拖放：欢迎页自己 acceptDrops(true)，若不同时实现拖放事件，Qt 不会
// 把事件冒泡到 MainWindow，拖到启动页会毫无反应。同时验证只接受本应用支持的
// 格式，并且图片/模型都按 FormatRegistry 分发到对应页面。
void MainWindowFeatureTest::welcomePageDropOpensFile()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* welcome = w.findChild<WelcomeWidget*>();
    auto* stackWidget = w.findChild<QStackedWidget*>();
    QVERIFY(welcome && stackWidget);
    QCOMPARE(stackWidget->currentIndex(), int(MainWindow::PageWelcome));

    // 拖拽进行中的“松开即可打开”遮罩默认隐藏
    auto* overlay = welcome->findChild<QFrame*>(QStringLiteral("dropOverlay"));
    QVERIFY(overlay);
    QVERIFY(!overlay->isVisible());

    const QDir tmpDir(settingsDir.path());

    // 1) 不支持的格式：拒绝拖放，且松手也不能切页
    const QString txtPath = tmpDir.filePath(QStringLiteral("note.txt"));
    {
        QFile f(txtPath);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("not a model");
    }
    {
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(txtPath)});
        QDragEnterEvent enter(QPoint(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(welcome, &enter);
        QVERIFY2(!enter.isAccepted(), "不支持的扩展名不应接受拖放");

        QDropEvent drop(QPointF(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(welcome, &drop);
    }
    QCOMPARE(stackWidget->currentIndex(), int(MainWindow::PageWelcome));

    // 2) 支持的图片：拖到欢迎页松手 -> 直接切到图片页
    QImage image(16, 16, QImage::Format_RGB32);
    image.fill(Qt::red);
    const QString pngPath = tmpDir.filePath(QStringLiteral("dropped.png"));
    QVERIFY(image.save(pngPath));
    {
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(pngPath)});
        QDragEnterEvent enter(QPoint(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(welcome, &enter);
        QVERIFY2(enter.isAccepted(), "受支持格式应接受拖放");
        QVERIFY2(overlay->isVisible(), "拖入受支持文件时应显示松开提示");

        QDropEvent drop(QPointF(20, 20), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(welcome, &drop);
    }
    QTRY_COMPARE(stackWidget->currentIndex(), int(MainWindow::PageImage));
    QVERIFY(!overlay->isVisible());
    QVERIFY(w.windowTitle().contains(QStringLiteral("dropped.png")));

    // 3) 支持的模型：拖到主窗口本体（非欢迎页）同样能打开
    {
        QMimeData mime;
        mime.setUrls({QUrl::fromLocalFile(m_cubeFile)});
        QDragEnterEvent enter(QPoint(40, 40), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&w, &enter);
        QVERIFY2(enter.isAccepted(), "模型文件应接受拖放");

        QDropEvent drop(QPointF(40, 40), Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(&w, &drop);
    }
    QTRY_COMPARE_WITH_TIMEOUT(stackWidget->currentIndex(), int(MainWindow::PageModel), 15000);

    QSettings::setDefaultFormat(savedFormat);
}

void MainWindowFeatureTest::exportSceneRoundTrip()
{
    // 模拟“导出当前场景”：取场景根节点写盘，再回读校验拓扑规模一致
    osg::ref_ptr<osg::Group> root = new osg::Group;
    root->addChild(makeCubeGeode(false));

    const QString target = QDir(m_tmp.path()).filePath(QStringLiteral("exported.osgb"));
    QVERIFY(osgDB::writeNodeFile(*root, target.toStdString()));
    QVERIFY(QFileInfo(target).size() > 0);

    ModelLoader loader;
    const ModelLoadResult reloaded = loader.loadResult(target);
    QVERIFY2(reloaded.error.isEmpty(), qPrintable(reloaded.error));
    QVERIFY(reloaded.node.valid());
    QCOMPARE(countTriangles(reloaded.node.get()), 12u);
    QCOMPARE(reloaded.info.vertexCount, 24);
}

void MainWindowFeatureTest::themesAndTranslations()
{
    const QStringList themes = {
        QStringLiteral(":/style/dark.qss"),
        QStringLiteral(":/style/light.qss"),
        QStringLiteral(":/style/nord.qss"),
        QStringLiteral(":/style/solarized.qss")
    };

    QStringList contents;
    for (const QString& path : themes)
    {
        QFile file(path);
        QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(
            QStringLiteral("主题样式缺失: %1").arg(path)));
        const QString css = QString::fromUtf8(file.readAll());
        QVERIFY2(css.size() > 500, qPrintable(
            QStringLiteral("主题样式内容过短: %1").arg(path)));
        contents << css;
    }
    for (int i = 0; i < contents.size(); ++i)
        for (int j = i + 1; j < contents.size(); ++j)
            QVERIFY2(contents[i] != contents[j], "存在重复的主题样式");

    // 应用样式不应崩溃
    for (const QString& css : contents)
        qApp->setStyleSheet(css);
    qApp->setStyleSheet(QString());

    // 翻译资源存在且语言切换生效
    QVERIFY(QFile::exists(QStringLiteral(":/translations/ModelViewer_zh_CN.qm")));
    QVERIFY(QFile::exists(QStringLiteral(":/translations/ModelViewer_en.qm")));

    I18nManager& i18n = I18nManager::instance();
    i18n.setLanguage(I18nManager::Chinese);
    QCOMPARE(i18n.currentLanguage(), I18nManager::Chinese);
    i18n.setLanguage(I18nManager::English);
    QCOMPARE(i18n.currentLanguage(), I18nManager::English);
    i18n.setLanguage(I18nManager::Chinese);
    QCOMPARE(i18n.currentLanguage(), I18nManager::Chinese);
}

// 回归：Dock 布局的保存/恢复。
// 早期版本给 Dock 没设 objectName，saveState 把 6 个 Dock 全存到同一个空
// 键上，restoreState 后启动时布局激活会访问已释放控件（0xC0000005，栈在
// QObject::blockSignals）。这里验证：Dock 均具备唯一名字、保存后重建
// 窗口并恢复布局能正常显示。
void MainWindowFeatureTest::mainWindowDockLayoutRestore()
{
    // 隔离 QSettings：改用临时 INI 目录，不能读写用户真实注册表配置
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    const int requiredDockCount = 6;
    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

        const QList<QDockWidget*> docks = w.findChildren<QDockWidget*>();
        QVERIFY2(docks.size() >= requiredDockCount, qPrintable(
            QStringLiteral("Dock 数量异常: %1").arg(docks.size())));

        QSet<QString> names;
        for (QDockWidget* dock : docks)
        {
            QVERIFY2(!dock->objectName().isEmpty(),
                     "存在未命名的 Dock，saveState/restoreState 会互相覆盖");
            QVERIFY2(!names.contains(dock->objectName()), qPrintable(
                QStringLiteral("Dock 名字重复: %1").arg(dock->objectName())));
            names.insert(dock->objectName());
        }

        // 走产品逻辑保存布局
        SettingsService::saveWindow(&w);
    }

    {
        // 重建窗口：setupUI 内部会自动 restoreWindow，此前的缺陷在
        // show() 阶段必崩，这里同时验证不崩与 Dock 仍在
        MainWindow w2;
        w2.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w2, 5000));
        QVERIFY(w2.findChildren<QDockWidget*>().size() >= requiredDockCount);
    }

    QSettings::setDefaultFormat(savedFormat);
}

// 回归：切换语言后菜单、Dock 标题、页签与表头必须同步重译。
// 早期版本 MainWindow::changeEvent 只重译了部分菜单（漏了“编辑”与“OSG
// 处理器”子菜单），SceneTreeDock / ModelInfoDock / NodeEditorDock 也没有
// 响应 LanguageChange，导致切换后标题与内容仍是旧语言。
void MainWindowFeatureTest::languageSwitchRetranslatesUi()
{
    QVERIFY(QFile::exists(QStringLiteral(":/translations/ModelViewer_zh_CN.qm")));
    QVERIFY(QFile::exists(QStringLiteral(":/translations/ModelViewer_en.qm")));

    // 隔离 QSettings，避免读到用户真实的窗口布局/最近文件
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto hasMenu = [&w](const QString& needle) {
        const QList<QMenu*> menus = w.findChildren<QMenu*>();
        for (QMenu* menu : menus)
            if (menu->title().contains(needle)) return true;
        return false;
    };
    auto hasAction = [&w](const QString& needle) {
        const QList<QAction*> actions = w.findChildren<QAction*>();
        for (QAction* action : actions)
            if (action->text().contains(needle)) return true;
        return false;
    };
    auto menuByTitle = [&w](const QString& title) -> QMenu* {
        const QList<QMenu*> menus = w.findChildren<QMenu*>();
        for (QMenu* menu : menus)
            if (menu->title() == title) return menu;
        return nullptr;
    };

    QDockWidget* sceneDock = w.findChild<QDockWidget*>(QStringLiteral("sceneTreeDock"));
    QDockWidget* infoDock  = w.findChild<QDockWidget*>(QStringLiteral("modelInfoDock"));
    QDockWidget* nodeDock  = w.findChild<QDockWidget*>(QStringLiteral("nodeEditorDock"));
    QVERIFY(sceneDock && infoDock && nodeDock);

    // 语言切换会重建页签，每次重新查找控件
    auto firstTabText = [nodeDock]() {
        QTabWidget* tabs = nodeDock->findChild<QTabWidget*>();
        return tabs ? tabs->tabText(0) : QString();
    };
    auto settle = []() {
        for (int i = 0; i < 3; ++i) QCoreApplication::processEvents();
    };

    // ---------------- 英文 ----------------
    I18nManager::instance().setLanguage(I18nManager::English);
    settle();
    QVERIFY2(hasMenu(QStringLiteral("Edit")), "切换英文后 Edit 菜单未重译");
    QVERIFY2(hasMenu(QStringLiteral("Handlers")), "切换英文后 OSG Handlers 子菜单未重译");
    QVERIFY2(hasAction(QStringLiteral("Undo")), "切换英文后撤销动作未重译");
    QVERIFY2(hasMenu(QStringLiteral("Panels")), "切换英文后 Panels 子菜单未重译");
    QVERIFY2(hasAction(QStringLiteral("Fit View")), "切换英文后适应视图动作未重译");
    {
        QMenu* panelsMenu = menuByTitle(QStringLiteral("Panels"));
        QVERIFY(panelsMenu);
        QVERIFY2(panelsMenu->actions().size() >= 6,
                 "View > Panels 未包含全部面板开关");
    }
    QCOMPARE(sceneDock->windowTitle(), QStringLiteral("Scene Tree"));
    QCOMPARE(sceneDock->toggleViewAction()->text(), QStringLiteral("Scene Tree"));
    QCOMPARE(infoDock->windowTitle(), QStringLiteral("Info"));
    QCOMPARE(firstTabText(), QStringLiteral("Transform"));
    {
        QTreeView* sceneView = sceneDock->findChild<QTreeView*>();
        QVERIFY(sceneView);
        QCOMPARE(sceneView->model()->headerData(0, Qt::Horizontal).toString(),
                 QStringLiteral("Node"));
        QTreeWidget* infoTree = infoDock->findChild<QTreeWidget*>();
        QVERIFY(infoTree);
        QCOMPARE(infoTree->headerItem()->text(0), QStringLiteral("Property"));
    }

    // 状态栏统计标签（无模型时的默认值与加载后的尺寸）也要跟随语言
    auto statusBarHas = [&w](const QString& needle) {
        const QList<QLabel*> labels = w.findChildren<QLabel*>();
        for (QLabel* label : labels)
            if (label->text().contains(needle)) return true;
        return false;
    };
    QVERIFY2(statusBarHas(QStringLiteral("Vertices: 0")), "英文状态下状态栏未显示英文统计标签");

    // 渲染开关子菜单：RenderOptionsBinder 必须用自身 tr() 上下文；早期用自定义
    // trMain 包装 QCoreApplication::translate，lupdate 提取不到字符串，
    // 导致中文下整个 Render Options 子菜单残留英文
    QVERIFY2(menuByTitle(QStringLiteral("Render Options")), "切换英文后渲染选项子菜单标题错误");
    {
        auto* lighting = w.findChild<QAction*>(QStringLiteral("actLighting"));
        QVERIFY(lighting);
        QCOMPARE(lighting->text(), QStringLiteral("Lighting (L)"));
    }

    const QString imagePath = QDir(settingsDir.path()).filePath(QStringLiteral("lang_test.png"));
    {
        QImage img(8, 4, QImage::Format_RGB32);
        img.fill(Qt::red);
        QVERIFY(img.save(imagePath));
    }
    w.loadModel(imagePath);
    settle();
    QVERIFY2(statusBarHas(QStringLiteral("Image: 8 x 4")), "加载图片后状态栏未显示英文图像尺寸");

    // ---------------- 中文 ----------------
    I18nManager::instance().setLanguage(I18nManager::Chinese);
    settle();
    QVERIFY2(hasMenu(QString::fromUtf8("编辑")), "切换中文后 Edit 菜单未重译");
    QVERIFY2(hasMenu(QString::fromUtf8("处理器")), "切换中文后 OSG 处理器子菜单未重译");
    QVERIFY2(hasAction(QString::fromUtf8("撤销")), "切换中文后撤销动作未重译");
    QVERIFY2(hasMenu(QString::fromUtf8("面板")), "切换中文后 Panels 子菜单未重译");
    QVERIFY2(hasAction(QString::fromUtf8("适应视图")), "切换中文后适应视图动作未重译");
    QCOMPARE(sceneDock->windowTitle(), QString::fromUtf8("场景树"));
    QCOMPARE(sceneDock->toggleViewAction()->text(), QString::fromUtf8("场景树"));
    QCOMPARE(infoDock->windowTitle(), QString::fromUtf8("属性"));
    QCOMPARE(firstTabText(), QString::fromUtf8("变换"));
    QVERIFY2(menuByTitle(QString::fromUtf8("渲染选项")), "切换中文后渲染选项子菜单未重译");
    {
        auto* lighting = w.findChild<QAction*>(QStringLiteral("actLighting"));
        QVERIFY(lighting);
        QCOMPARE(lighting->text(), QString::fromUtf8("光照 (L)"));
    }
    QVERIFY2(statusBarHas(QString::fromUtf8("图像：8 x 4")), "切换中文后状态栏图像尺寸未重译");
    {
        QTreeView* sceneView = sceneDock->findChild<QTreeView*>();
        QVERIFY(sceneView);
        QCOMPARE(sceneView->model()->headerData(0, Qt::Horizontal).toString(),
                 QString::fromUtf8("节点"));
        QTreeWidget* infoTree = infoDock->findChild<QTreeWidget*>();
        QVERIFY(infoTree);
        QCOMPARE(infoTree->headerItem()->text(0), QString::fromUtf8("属性"));
    }

    QSettings::setDefaultFormat(savedFormat);
}

// 回归：Info 面板在语言切换时依赖“重建函数”重画整棵树。重建函数一开头
// 就会 clearInfo()，即把自身 m_rebuild 置空；早期实现直接调用 m_rebuild()，
// 回调对象在执行途中被析构，捕获的 filePath / ModelInfo 随之释放，之后
// 继续读取即 use-after-free（随机 0xC0000005，栈在 QFileInfo 构造）。
void MainWindowFeatureTest::infoDockRebuildAfterLanguageSwitch()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    const QString imagePath = QDir(settingsDir.path()).filePath(QStringLiteral("info_rebuild.png"));
    {
        QImage img(8, 4, QImage::Format_RGB32);
        img.fill(Qt::green);
        QVERIFY(img.save(imagePath));
    }

    I18nManager::instance().setLanguage(I18nManager::English);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto settle = []() {
        for (int i = 0; i < 3; ++i) QCoreApplication::processEvents();
    };

    w.loadModel(imagePath);
    settle();

    auto* infoDock = w.findChild<ModelInfoDock*>();
    QVERIFY(infoDock);
    QTreeWidget* tree = infoDock->findChild<QTreeWidget*>();
    QVERIFY(tree);

    auto treeHasValue = [tree](const QString& value) {
        for (int g = 0; g < tree->topLevelItemCount(); ++g)
        {
            const QTreeWidgetItem* group = tree->topLevelItem(g);
            for (int r = 0; r < group->childCount(); ++r)
                if (group->child(r)->text(1) == value) return true;
        }
        return false;
    };

    QVERIFY2(treeHasValue(QStringLiteral("8")), "加载图像后 Info 面板未显示图像宽度");
    QVERIFY2(treeHasValue(QStringLiteral("4")), "加载图像后 Info 面板未显示图像高度");

    // 往返切换语言：每次都会走 Info 面板的重建路径
    I18nManager::instance().setLanguage(I18nManager::Chinese);
    settle();
    QVERIFY2(treeHasValue(QStringLiteral("8")), "切中文后 Info 面板未能重建图像信息");
    QCOMPARE(tree->headerItem()->text(0), QString::fromUtf8("属性"));

    I18nManager::instance().setLanguage(I18nManager::English);
    settle();
    QVERIFY2(treeHasValue(QStringLiteral("8")), "切回英文后 Info 面板未能重建图像信息");
    QCOMPARE(tree->headerItem()->text(0), QStringLiteral("Property"));

    QSettings::setDefaultFormat(savedFormat);
}

// 回归：主菜单及其各级子菜单中的可点击项必须都带图标。
// 早期版本大量菜单项只有文字没有图标（清除最近、删除/隐藏/复制节点、
// 适应视图、显示模式、相机操纵器、渲染开关、OSG 处理器、语言与主题等），
// 新增菜单项漏配图标时这里会直接报出“哪一级菜单 > 哪一项”。
void MainWindowFeatureTest::menuItemsHaveIcons()
{
    // 隔离 QSettings，避免读到用户真实的窗口布局/最近文件
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    QStringList missing;
    auto visit = [&missing](auto&& self, QMenu* menu) -> void {
        for (QAction* action : menu->actions())
        {
            if (action->isSeparator() || !action->isEnabled())
                continue;
            if (action->icon().isNull())
                missing << menu->title() + QStringLiteral(" > ") + action->text();
            if (action->menu())
                self(self, action->menu());
        }
    };
    // 顶层菜单栏（文件/编辑/视图…）按惯例不显示图标，只检查其下拉内容
    for (QAction* top : w.menuBar()->actions())
        if (top->menu())
            visit(visit, top->menu());

    QVERIFY2(missing.isEmpty(), qPrintable(
        QStringLiteral("以下菜单项缺少图标:\n") + missing.join(QLatin1Char('\n'))));

    QSettings::setDefaultFormat(savedFormat);
}

// 工具栏：标准视图/正交、剖切面板、测量、出图这些新增入口必须同时出现在
// 工具栏上（不能只有菜单入口），且下拉按钮与主菜单共用同一批 QAction。
void MainWindowFeatureTest::toolBarHostsNewFeatureActions()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* toolBar = w.findChild<QToolBar*>(QStringLiteral("mainToolBar"));
    QVERIFY(toolBar);

    const QList<QAction*> toolbarActions = toolBar->actions();
    auto requireOnToolBar = [&toolbarActions](QAction* action, const char* what) {
        QVERIFY2(action && toolbarActions.contains(action), what);
    };
    requireOnToolBar(w.findChild<QAction*>(QStringLiteral("actViewsTool")), "工具栏缺少标准视图入口");
    requireOnToolBar(w.findChild<QAction*>(QStringLiteral("actMeasureTool")), "工具栏缺少测量入口");
    requireOnToolBar(w.findChild<QAction*>(QStringLiteral("actRenderImage")), "工具栏缺少出图入口");

    auto* sectionDock = w.findChild<QDockWidget*>(QStringLiteral("sectionDock"));
    QVERIFY2(sectionDock, "未找到剖切面板");
    requireOnToolBar(w.findChild<QAction*>(QStringLiteral("actSectionPlane")), "工具栏缺少剖切入口");

    // 剖切面板与滤镜等 Dock 共用一组标签页：显式入口必须 show() + raise()，
    // 否则点击只切换整块停靠区的可见性，被其他标签页盖住时用户看不到任何变化
    auto* sectionAction = w.findChild<QAction*>(QStringLiteral("actSectionPlane"));
    QVERIFY(sectionAction);
    if (!sectionAction->isChecked())
        sectionAction->trigger();
    QVERIFY2(sectionAction->isChecked(), "剖切入口未被勾选");
    QVERIFY2(sectionDock->isVisible(), "剖切入口未把面板提到最前");
    auto* osgWidget = w.findChild<OSGWidget*>();
    QVERIFY(osgWidget);
    QVERIFY2(osgWidget->isSectionEnabled(), "剖切入口未启用剖切");

    // 再次触发应把面板收回
    sectionAction->trigger();
    QVERIFY2(!sectionDock->isVisible(), "再次触发未隐藏剖切面板");

    // 下拉按钮的子菜单与主菜单共用 action：菜单里的勾选/重译会直接反映到工具栏
    auto requireInMenu = [&w](const char* toolName, const char* childName) {
        auto* tool = w.findChild<QAction*>(QLatin1String(toolName));
        QVERIFY2(tool && tool->menu(), toolName);
        QVERIFY2(tool->menu()->actions().contains(w.findChild<QAction*>(QLatin1String(childName))),
                 childName);
    };
    requireInMenu("actViewsTool", "actFrontView");
    requireInMenu("actViewsTool", "actOrthographic");
    requireInMenu("actMeasureTool", "actMeasureDistance");
    requireInMenu("actMeasureTool", "actClearMeasure");
    requireInMenu("actMeasureTool", "actExitMeasure");

    QSettings::setDefaultFormat(savedFormat);
}

// 主窗口：3D 视图里的键盘操作必须与 View 菜单勾选双向同步，节点编辑器的
// Scene 页签也共用同一份光照开关（菜单/键盘/面板三处不能出现分歧）。
void MainWindowFeatureTest::mainWindowKeyboardMenuSync()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* widget = w.findChild<OSGWidget*>();
    auto* dock = w.findChild<NodeEditorDock*>();
    QVERIFY(widget && dock);

    auto actionOf = [&w](const char* name) {
        return w.findChild<QAction*>(QLatin1String(name));
    };
    QAction* lighting = actionOf("actLighting");
    QAction* textures = actionOf("actTextures");
    QAction* backface = actionOf("actBackfaceDrawing");
    QAction* offscreen = actionOf("actOffscreenFramebuffer");
    QAction* solid = actionOf("actSolidDisplay");
    QAction* wireframe = actionOf("actWireframeDisplay");
    QAction* points = actionOf("actPointsDisplay");
    QAction* cycle = actionOf("actCycleDisplayMode");
    QAction* trackball = actionOf("actTrackballManipulator");
    QAction* flight = actionOf("actFlightManipulator");
    QAction* terrain = actionOf("actTerrainManipulator");
    QVERIFY(lighting && textures && backface && offscreen);
    QVERIFY(solid && wireframe && points && cycle);
    QVERIFY(trackball && flight && terrain);

    auto* lightChk = dock->findChild<QCheckBox*>(QStringLiteral("chkLightEnabled"));
    QVERIFY(lightChk);

    osg::ref_ptr<osg::Group> root = new osg::Group;
    osg::ref_ptr<osg::Geode> cube = makeCubeGeode(false);
    root->addChild(cube.get());
    widget->setSceneData(root.get());
    QTest::qWait(200);

    // ---- L：键盘关闭光照 → 菜单勾选与 Scene 页签复选框同步取消 ----
    sendKey(widget, Qt::Key_L, QStringLiteral("l"));
    QVERIFY(!widget->isLightEnabled());
    QVERIFY2(!lighting->isChecked(), "键盘关闭光照后菜单勾选未同步");
    QVERIFY2(!lightChk->isChecked(), "键盘关闭光照后 Scene 页签复选框未同步");
    // 菜单点击重新打开 → 渲染控件与页面复选框跟随
    lighting->trigger();
    QVERIFY(lighting->isChecked());
    QVERIFY(widget->isLightEnabled());
    QVERIFY(lightChk->isChecked());

    // ---- T / B / E：键盘与菜单双向切换 ----
    sendKey(widget, Qt::Key_T, QStringLiteral("t"));
    QVERIFY(!widget->isTextureEnabled());
    QVERIFY(!textures->isChecked());
    textures->trigger();
    QVERIFY(widget->isTextureEnabled());
    QVERIFY(textures->isChecked());

    sendKey(widget, Qt::Key_B, QStringLiteral("b"));
    QVERIFY(!widget->isBackfaceDrawingEnabled());
    QVERIFY(!backface->isChecked());
    backface->trigger();
    QVERIFY(widget->isBackfaceDrawingEnabled());
    QVERIFY(backface->isChecked());

    sendKey(widget, Qt::Key_E, QStringLiteral("e"));
    QVERIFY(widget->isOffscreenFramebufferEnabled());
    QVERIFY(offscreen->isChecked());
    offscreen->trigger();
    QVERIFY(!widget->isOffscreenFramebufferEnabled());
    QVERIFY(!offscreen->isChecked());

    // ---- W 键与 Cycle Display Mode 菜单共用循环逻辑 ----
    QCOMPARE(widget->displayMode(), OSGWidget::Solid);
    sendKey(widget, Qt::Key_W, QStringLiteral("w"));
    QCOMPARE(widget->displayMode(), OSGWidget::Wireframe);
    QVERIFY2(wireframe->isChecked(), "W 键切到线框后菜单勾选未同步");
    cycle->trigger(); // 线框 → 点
    QCOMPARE(widget->displayMode(), OSGWidget::Points);
    QVERIFY(points->isChecked());
    cycle->trigger(); // 点 → 实体
    QCOMPARE(widget->displayMode(), OSGWidget::Solid);
    QVERIFY(solid->isChecked());

    // ---- 1-4 键与 Camera Manipulator 菜单共用切换逻辑 ----
    QVERIFY(trackball->isChecked());
    sendKey(widget, Qt::Key_2, QStringLiteral("2"));
    QCOMPARE(widget->manipulatorType(), OSGWidget::Flight);
    QVERIFY2(flight->isChecked(), "2 键切到飞行操纵器后菜单勾选未同步");
    QVERIFY(!trackball->isChecked());
    sendKey(widget, Qt::Key_4, QStringLiteral("4"));
    QCOMPARE(widget->manipulatorType(), OSGWidget::Terrain);
    QVERIFY(terrain->isChecked());
    trackball->trigger();
    QCOMPARE(widget->manipulatorType(), OSGWidget::Trackball);
    QVERIFY(trackball->isChecked());

    QSettings::setDefaultFormat(savedFormat);
}

void MainWindowFeatureTest::openMultipleModels()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    // 第二个模型整体右移：两个模型共存时取景包围盒的跨度才会明显变大
    const QString shifted = QDir(m_tmp.path()).filePath(QStringLiteral("feature_cube_x4.osgb"));
    {
        osg::ref_ptr<osg::Group> root = new osg::Group;
        osg::ref_ptr<osg::MatrixTransform> mt =
            new osg::MatrixTransform(osg::Matrix::translate(4.0, 0.0, 0.0));
        mt->addChild(makeCubeGeode(false));
        root->addChild(mt.get());
        QVERIFY(osgDB::writeNodeFile(*root, shifted.toStdString()));
    }

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* viewer = w.findChild<OSGWidget*>();
    auto* stack  = w.findChild<QStackedWidget*>();
    QVERIFY(viewer && stack);
    QVERIFY(viewer->getSceneData() == nullptr);

    auto sceneWidth = [viewer]() -> double {
        osg::Node* node = viewer->getSceneData();
        if (!node)
            return 0.0;
        osg::ComputeBoundsVisitor bounds;
        bounds.setTraversalMask(~OSGWidget::HIGHLIGHT_NODE_MASK);
        node->accept(bounds);
        const osg::BoundingBox& bb = bounds.getBoundingBox();
        return bb.valid() ? bb.xMax() - bb.xMin() : 0.0;
    };

    w.openFiles(QStringList{ m_cubeFile, shifted });

    // 单个立方体跨度 2；两个叠加后应明显超过 3
    QTRY_VERIFY_WITH_TIMEOUT(sceneWidth() > 3.0, 20000);
    QVERIFY2(stack->currentIndex() == int(MainWindow::PageModel),
             "打开多个模型后未切到模型页");
    // 多模型共存后不再有唯一的用户根，导出回退到内容根
    QVERIFY(viewer->getModelRoot() == nullptr);

    QSettings::setDefaultFormat(savedFormat);
}

void MainWindowFeatureTest::importModelsAppends()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    const QString shifted = QDir(m_tmp.path()).filePath(QStringLiteral("feature_cube_x4.osgb"));
    {
        osg::ref_ptr<osg::Group> root = new osg::Group;
        osg::ref_ptr<osg::MatrixTransform> mt =
            new osg::MatrixTransform(osg::Matrix::translate(4.0, 0.0, 0.0));
        mt->addChild(makeCubeGeode(false));
        root->addChild(mt.get());
        QVERIFY(osgDB::writeNodeFile(*root, shifted.toStdString()));
    }

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* viewer = w.findChild<OSGWidget*>();
    auto* stack  = w.findChild<QStackedWidget*>();
    QVERIFY(viewer && stack);

    auto childCount = [viewer]() -> int {
        osg::Node* node = viewer->getSceneData();
        auto* group = node ? node->asGroup() : nullptr;
        return group ? static_cast<int>(group->getNumChildren()) : -1;
    };

    w.loadModel(m_cubeFile);
    QTRY_VERIFY_WITH_TIMEOUT(childCount() >= 1, 20000);
    const int before = childCount();

    // 导入：追加而不是替换
    w.importFiles(QStringList{ shifted });
    QTRY_COMPARE_WITH_TIMEOUT(childCount(), before + 1, 20000);
    QCOMPARE(stack->currentIndex(), int(MainWindow::PageModel));

    // 图片没有导入语义：场景与当前页面都不应变化
    QImage img(8, 4, QImage::Format_RGB32);
    img.fill(Qt::blue);
    const QString png = QDir(settingsDir.path()).filePath(QStringLiteral("import_denied.png"));
    QVERIFY(img.save(png));

    w.importFiles(QStringList{ png });
    QTest::qWait(200);
    QCOMPARE(childCount(), before + 1);
    QCOMPARE(stack->currentIndex(), int(MainWindow::PageModel));

    QSettings::setDefaultFormat(savedFormat);
}

void MainWindowFeatureTest::openMultipleVectorsMerges()
{
    const auto savedLanguage = I18nManager::instance().currentLanguage();

    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    QTemporaryDir dataDir;
    QVERIFY(dataDir.isValid());

    const auto writePoints = [](const QString& path, int offset) -> bool {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
            return false;

        QString json = QStringLiteral("{\"type\":\"FeatureCollection\",\"features\":[");
        for (int i = 0; i < 2; ++i)
        {
            if (i > 0)
                json += QLatin1Char(',');
            json += QStringLiteral("{\"type\":\"Feature\",\"geometry\":{\"type\":\"Point\","
                                   "\"coordinates\":[%1,%2]},\"properties\":{\"id\":%3}}")
                        .arg(offset + i).arg(offset + i).arg(i);
        }
        json += QStringLiteral("]}");
        file.write(json.toUtf8());
        return true;
    };

    const QString firstFile  = dataDir.filePath(QStringLiteral("points_a.geojson"));
    const QString secondFile = dataDir.filePath(QStringLiteral("points_b.geojson"));
    QVERIFY(writePoints(firstFile, 0));
    QVERIFY(writePoints(secondFile, 10));

    {
        MainWindow w;
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

        // MainWindow 构造时会把语言重置为系统语言，必须在窗口创建后再切
        I18nManager::instance().setLanguage(I18nManager::English);

        auto* stack = w.findChild<QStackedWidget*>();
        QVERIFY(stack);

        w.openFiles(QStringList{ firstFile, secondFile });

        // 矢量为异步加载：等待两个文件都读完并合并完成
        QVERIFY(QTest::qWaitFor([&] {
            return stack->currentIndex() == int(MainWindow::PageVector)
                && anyLabelContains(w, QStringLiteral("Features: 4"));
        }, 20000));

        // 两个文件各 2 个点，合并后要素数应为 4
        QStringList labelTexts;
        for (QLabel* label : w.findChildren<QLabel*>())
            labelTexts << label->text();
        QVERIFY2(anyLabelContains(w, QStringLiteral("Features: 4")),
                 qPrintable(QStringLiteral("labels: %1").arg(labelTexts.join(" | "))));
        QVERIFY(w.windowTitle().contains(QStringLiteral("points_a.geojson")));
    }

    QSettings::setDefaultFormat(savedFormat);
    I18nManager::instance().setLanguage(savedLanguage);
}

void MainWindowFeatureTest::openImagesKeepsFirst()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    const QString firstPath  = QDir(settingsDir.path()).filePath(QStringLiteral("first_10x6.png"));
    const QString secondPath = QDir(settingsDir.path()).filePath(QStringLiteral("second_40x30.png"));
    {
        QImage first(10, 6, QImage::Format_RGB32);
        first.fill(Qt::red);
        QVERIFY(first.save(firstPath));

        QImage second(40, 30, QImage::Format_RGB32);
        second.fill(Qt::blue);
        QVERIFY(second.save(secondPath));
    }

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* viewer = w.findChild<ImageViewerWidget*>();
    auto* stack  = w.findChild<QStackedWidget*>();
    QVERIFY(viewer && stack);

    w.openFiles(QStringList{ firstPath, secondPath });

    // 只打开第一张，后面的直接忽略
    QCOMPARE(stack->currentIndex(), int(MainWindow::PageImage));
    QCOMPARE(viewer->imageWidth(), 10);
    QCOMPARE(viewer->imageHeight(), 6);
    QVERIFY(w.windowTitle().contains(QStringLiteral("first_10x6.png")));

    QSettings::setDefaultFormat(savedFormat);
}

// 偏好设置：对话框回显当前设置，接受后写回 SettingsService；
// 主窗口工具菜单里应有入口且已带图标。
//
// 注意：本项目没有可用的 QSettings 隔离手段（setPath 对已构造的服务无效），
// 用例会读写真实用户配置，因此先记下原值，结束时全部写回。
void MainWindowFeatureTest::preferencesDialogRoundTrip()
{
    const int     originalTheme     = SettingsService::theme();
    const int     originalUndoLimit = SettingsService::undoLimit();
    const int     originalMaxRecent = SettingsService::maxRecentFiles();
    const bool    originalOnDemand  = SettingsService::onDemandRendering();
    const QString originalLogDir    = SettingsService::logDirectory();

    {
        PreferencesDialog dialog;
        auto* themeCombo = dialog.findChild<QComboBox*>(QStringLiteral("cmbPreferencesTheme"));
        auto* undoSpin   = dialog.findChild<QSpinBox*>(QStringLiteral("spinUndoLimit"));
        auto* recentSpin = dialog.findChild<QSpinBox*>(QStringLiteral("spinMaxRecentFiles"));
        auto* onDemand   = dialog.findChild<QCheckBox*>(QStringLiteral("chkOnDemandRendering"));
        auto* logEdit    = dialog.findChild<QLineEdit*>(QStringLiteral("editLogDirectory"));
        QVERIFY(themeCombo && undoSpin && recentSpin && onDemand && logEdit);

        // 打开时应回显当前配置
        QCOMPARE(themeCombo->currentData().toInt(), originalTheme);
        QCOMPARE(undoSpin->value(), originalUndoLimit);
        QCOMPARE(recentSpin->value(), originalMaxRecent);
        QCOMPARE(onDemand->isChecked(), originalOnDemand);
        QCOMPARE(logEdit->text(), originalLogDir);

        const int nordIndex = themeCombo->findData(int(ThemeController::Nord));
        QVERIFY(nordIndex >= 0);
        themeCombo->setCurrentIndex(nordIndex);
        undoSpin->setValue(42);
        recentSpin->setValue(3);
        onDemand->setChecked(false);
        logEdit->setText(QStringLiteral("D:/modelviewer-logs"));
        dialog.accept();
    }

    QCOMPARE(SettingsService::theme(), int(ThemeController::Nord));
    QCOMPARE(SettingsService::undoLimit(), 42);
    QCOMPARE(SettingsService::maxRecentFiles(), 3);
    QCOMPARE(SettingsService::onDemandRendering(), false);
    QCOMPARE(SettingsService::logDirectory(), QStringLiteral("D:/modelviewer-logs"));

    // 主窗口入口：工具菜单里的 Preferences 动作必须有图标（与菜单风格一致）
    MainWindow w;
    auto* prefs = w.findChild<QAction*>(QStringLiteral("actPreferences"));
    QVERIFY(prefs);
    QVERIFY(!prefs->text().isEmpty());
    QVERIFY(!prefs->icon().isNull());

    // 恢复用户原配置
    SettingsService::setTheme(originalTheme);
    SettingsService::setUndoLimit(originalUndoLimit);
    SettingsService::setMaxRecentFiles(originalMaxRecent);
    SettingsService::setOnDemandRendering(originalOnDemand);
    SettingsService::setLogDirectory(originalLogDir);
}

// 回归：启动默认激活场景树标签页，且 Esc 不再关闭程序、也不打断 3D 渲染。
// 场景树与“操作记录”是左侧停靠区里的两个标签页：Dock 创建顺序 + restoreState
// 会把上次激活的页签（历史面板）恢复到最前，启动后必须仍看到场景树。
// Esc 曾经直连 QMainWindow::close：模型加载后焦点在 3D 视图，误按一下就退出
// 整个程序；现在只退出全屏，退出入口是 File → Exit / Ctrl+Q。
// 改成“不关窗口”后暴露出第二个问题：Esc 的 keyRelease 仍被转给 osgViewer，
// 而 viewer 默认把 Esc 当作“结束渲染循环”（setKeyEventSetsDone），done 置位后
// frame() 不再推进也不清屏，3D 视口整片花屏。
void MainWindowFeatureTest::sceneTreeTabIsDefaultAndEscDoesNotQuit()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* treeDock    = w.findChild<SceneTreeDock*>();
    auto* historyDock = w.findChild<QDockWidget*>(QStringLiteral("historyDock"));
    auto* widget      = w.findChild<OSGWidget*>();
    QVERIFY(treeDock && historyDock && widget);

    // 两个 Dock 是同一页签组里的标签页：它们都算 “可见”（Qt 不隐藏非当前
    // 标签），真正决定显示的是停靠区页签栏的当前页；按 Dock 标题定位页签栏
    QTabBar* dockTabs = nullptr;
    for (QTabBar* candidate : w.findChildren<QTabBar*>()) {
        for (int i = 0; i < candidate->count(); ++i) {
            if (candidate->tabText(i) == historyDock->windowTitle()) {
                dockTabs = candidate;
                break;
            }
        }
        if (dockTabs)
            break;
    }
    QVERIFY2(dockTabs, "找不到场景树/操作记录所在的页签栏");
    QVERIFY2(dockTabs->currentIndex() >= 0, "页签栏没有当前页");
    QVERIFY2(dockTabs->tabText(dockTabs->currentIndex()) == treeDock->windowTitle(),
             qPrintable(QStringLiteral("当前页签是 %1，应为 %2")
                            .arg(dockTabs->tabText(dockTabs->currentIndex()), treeDock->windowTitle())));

    // 真实场景：打开模型后焦点在 3D 视图。这里必须走 loadModel —— 主窗口
    // 平时停在欢迎页（QStackedWidget 第 0 页），OSGWidget 只有切到前台才会
    // 真正出帧，否则算不出“帧是否推进”
    w.loadModel(m_cubeFile);
    QTRY_VERIFY_WITH_TIMEOUT(widget->isVisible() && widget->getSceneData() != nullptr, 20000);
    QTest::qWait(300);
    widget->setFocus(Qt::OtherFocusReason);

    // 控件层 Esc 语义不变（仍发 exitRequested），主窗口不再据此关窗口
    QSignalSpy exitSpy(widget, &OSGWidget::exitRequested);
    QVERIFY(exitSpy.isValid());
    QTest::keyClick(widget, Qt::Key_Escape);
    QCOMPARE(exitSpy.count(), 1);
    QVERIFY2(w.isVisible(), "Esc 不应关闭主窗口（退出走 File → Exit / Ctrl+Q）");

    // keyClick 的 press/release 是进 OSG 事件队列、由帧循环里的事件遍历消费的，
    // 必须让出几帧才能断言“渲染循环没被 Esc 打断”
    QTest::qWait(200);

    // 回归：osgViewer 默认把 Esc 当成“结束渲染循环”的按键（ViewerBase::
    // setKeyEventSetsDone 默认 KEY_Escape）。一旦 done 置位，frame() 直接返回，
    // 既不清屏也不出帧，Qt 合成出的就是上一帧残留 + 未初始化噪点（花屏）。
    // 因此 Esc 不仅要“不退出程序”，还不能打断渲染循环。
    osgViewer::Viewer* viewer = widget->getViewer();
    QVERIFY(viewer);
    QVERIFY2(!viewer->done(), "Esc 后 osgViewer 进入了 done 状态，frame() 停摆会花屏");
    const unsigned frameBefore =
        viewer->getFrameStamp() ? viewer->getFrameStamp()->getFrameNumber() : 0;
    widget->update();
    QTRY_VERIFY_WITH_TIMEOUT(
        (viewer->getFrameStamp() ? viewer->getFrameStamp()->getFrameNumber() : 0) > frameBefore,
        3000);
    QVERIFY2(nonBackgroundPixels(widget->grabFramebuffer(), qRgb(51, 51, 64)) > 200,
             "Esc 后 3D 视口看不到模型像素（画面被花屏覆盖）");

    // 全屏时 Esc 退回普通窗口，同样不退出
    w.showFullScreen();
    QTRY_VERIFY_WITH_TIMEOUT(w.isFullScreen(), 3000);
    QTest::keyClick(widget, Qt::Key_Escape);
    QTRY_VERIFY_WITH_TIMEOUT(!w.isFullScreen(), 3000);
    QVERIFY(w.isVisible());
    // 全屏往返（含 resizeGL）后渲染循环同样必须仍然活着
    QVERIFY2(!viewer->done(), "全屏 Esc 后 osgViewer 进入了 done 状态，frame() 停摆会花屏");

    QSettings::setDefaultFormat(savedFormat);
}

// 回归：窗口图标由 app-icon.svg 模板按主题强调色着色渲染。模板里用了多层
// 渐变/叠加来造立体感，一旦写出 QSvgRenderer 不支持的写法，图标会静默变空，
// 本用例验证它确实能渲染出底板 + 立方体。
void MainWindowFeatureTest::appIconRendersCurrentTheme()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    // 图标颜色跟随当前主题强调色，这里只验证“能渲染出底板 + 立方体”，不锁具体色相：
    // 设置服务的读写会落到真实用户配置（见 preferencesDialogRoundTrip 的说明），
    // 用例不写入主题，避免改到开发机上的实际配色。
    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    const QIcon icon = w.windowIcon();
    QVERIFY2(!icon.isNull(), "窗口图标缺失（app-icon.svg 可能无法解析）");
    const QImage img = icon.pixmap(QSize(256, 256)).toImage().convertToFormat(QImage::Format_ARGB32);
    QVERIFY2(!img.isNull(), "窗口图标取不到 pixmap");

    int tilePixels = 0;     // 底板（有颜色的不透明像素）
    int brightPixels = 0;   // 立方体亮面
    for (int y = 0; y < img.height(); ++y)
        for (int x = 0; x < img.width(); ++x)
        {
            const QColor c = img.pixelColor(x, y);
            if (c.alpha() < 200)
                continue;
            if (c.lightness() > 200)
                ++brightPixels;
            else if (c.saturation() > 40)
                ++tilePixels;
        }

    QVERIFY2(tilePixels > 20000, qPrintable(QStringLiteral("窗口图标看不到底板（%1）").arg(tilePixels)));
    QVERIFY2(brightPixels > 2000, qPrintable(QStringLiteral("窗口图标看不到立方体亮面（%1）").arg(brightPixels)));

    QSettings::setDefaultFormat(savedFormat);
}

int main(int argc, char** argv)
{
    return runFeatureTests<MainWindowFeatureTest>(argc, argv);
}

#include "tst_mainwindow.moc"

