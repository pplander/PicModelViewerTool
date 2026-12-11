// 加载器测试：同步/异步模型加载，栅格数据异步加载到图片页。
//
// 由 tst_features.cpp 按模块拆分而来：公共夹具见 FeatureTestBase.h，
// 事件注入与几何构造工具见 FeatureTestSupport.h。
#include "FeatureTestBase.h"

class LoaderFeatureTest : public FeatureTestBase
{
    Q_OBJECT

private slots:
    void initTestCase() { initFixture(); }
    void cleanupTestCase() { cleanupFixture(); }

    void loaderRoundTrip();
    void asyncLoader();
    void rasterLoadIsAsync();
};

void LoaderFeatureTest::loaderRoundTrip()
{
    ModelLoader loader;
    const ModelLoadResult result = loader.loadResult(m_cubeFile);
    QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
    QVERIFY(result.node.valid());
    QCOMPARE(result.info.vertexCount, 36);
    QCOMPARE(countTriangles(result.node.get()), 12u);
    QVERIFY(FormatRegistry::isModel(m_cubeFile));
}

void LoaderFeatureTest::asyncLoader()
{
    AsyncModelLoader loader;
    QSignalSpy spy(&loader, &AsyncModelLoader::loadResultReady);
    loader.requestLoad(m_cubeFile);
    QTRY_VERIFY_WITH_TIMEOUT(spy.count() > 0, 15000);
    const ModelLoadResult result = spy.at(0).at(0).value<ModelLoadResult>();
    QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
    QVERIFY(result.node.valid());
}

// 栅格加载必须异步：openFiles 立即返回，结果回到事件循环后自动切页并显示
void LoaderFeatureTest::rasterLoadIsAsync()
{
    const QSettings::Format savedFormat = QSettings::defaultFormat();
    QTemporaryDir settingsDir;
    QVERIFY(settingsDir.isValid());
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
    QSettings::setDefaultFormat(QSettings::IniFormat);

    const QString tif = createGeoTiff(m_tmp.path(), QStringLiteral("async_raster.tif"));
    QVERIFY2(!tif.isEmpty(), "failed to create GeoTIFF fixture");

    MainWindow w;
    w.show();
    QVERIFY(QTest::qWaitForWindowExposed(&w, 5000));

    auto* viewer = w.findChild<ImageViewerWidget*>();
    auto* stack  = w.findChild<QStackedWidget*>();
    QVERIFY(viewer && stack);

    w.openFiles(QStringList{ tif });
    // 未经过事件循环：结果尚未到达，不能已经切到图片页
    QVERIFY(stack->currentIndex() != int(MainWindow::PageImage));

    QVERIFY(QTest::qWaitFor([&] {
        return stack->currentIndex() == int(MainWindow::PageImage);
    }, 20000));
    QCOMPARE(viewer->imageWidth(), 64);
    QCOMPARE(viewer->imageHeight(), 48);
    QVERIFY(w.windowTitle().contains(QStringLiteral("async_raster.tif")));

    QSettings::setDefaultFormat(savedFormat);
}

int main(int argc, char** argv)
{
    return runFeatureTests<LoaderFeatureTest>(argc, argv);
}

#include "tst_loader.moc"

