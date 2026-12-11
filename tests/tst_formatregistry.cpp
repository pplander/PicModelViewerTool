#include "core/FormatRegistry.h"

#include <QtTest>

class FormatRegistryTest : public QObject
{
    Q_OBJECT

private slots:
    void categoryResolution();
    void priorityOrder();
    void extensionsAreNormalized();
    void globPatternsAreStarPrefixed();
    void exportFormats();
    void loaderSplit();
    void supportedFilterCoversAllExtensions();
    void importableFilterCoversModelsAndVectors();
};

void FormatRegistryTest::categoryResolution()
{
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral("osgb")), FileCategory::Model);
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral("OBJ")), FileCategory::Model);
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral("fbx")), FileCategory::Model);
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral("png")), FileCategory::Image);
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral("jpg")), FileCategory::Image);
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral("tif")), FileCategory::Raster);
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral("shp")), FileCategory::Vector);
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral(".geojson")), FileCategory::Vector);
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral("unknown-format")), FileCategory::Unknown);

    // 传整个路径也应能识别
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral("D:/models/sample.OSGB")), FileCategory::Model);
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral("D:/data/landuse.shp")), FileCategory::Vector);

    QVERIFY(FormatRegistry::isSupported(QStringLiteral("glb")));
    QVERIFY(!FormatRegistry::isSupported(QStringLiteral("no-such-ext")));
}

void FormatRegistryTest::priorityOrder()
{
    // tif 既能被 Qt 当图片也能被 GDAL 当栅格：注册表归入栅格，保证以地理栅格方式打开
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral("tif")), FileCategory::Raster);
    QVERIFY(FormatRegistry::isRaster(QStringLiteral("tif")));
    QVERIFY(!FormatRegistry::isImage(QStringLiteral("tif")));

    // dxf 是 CAD 三维格式，历史版本走 OSG 模型管线，不能退化到矢量查看器
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral("dxf")), FileCategory::Model);
    QVERIFY(FormatRegistry::isModel(QStringLiteral("dxf")));
    QVERIFY(!FormatRegistry::isVector(QStringLiteral("dxf")));

    // 常见矢量格式不应被其它类别抢走
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral("json")), FileCategory::Vector);
    QCOMPARE(FormatRegistry::categoryOf(QStringLiteral("csv")), FileCategory::Vector);
}

void FormatRegistryTest::extensionsAreNormalized()
{
    const QStringList all = FormatRegistry::allExtensions();
    QVERIFY(!all.isEmpty());

    for (const QString& ext : all)
    {
        QVERIFY2(!ext.isEmpty(), "extension must not be empty");
        QVERIFY2(!ext.startsWith(QLatin1Char('.')), qPrintable(ext));
        QCOMPARE(ext, ext.toLower());
    }

    // 排序且无重复
    QStringList sorted = all;
    sorted.sort();
    QCOMPARE(all, sorted);

    QStringList deduped;
    for (const QString& ext : all)
    {
        if (deduped.isEmpty() || deduped.last() != ext)
            deduped.append(ext);
    }
    QCOMPARE(all, deduped);
}

void FormatRegistryTest::globPatternsAreStarPrefixed()
{
    const QStringList models = FormatRegistry::globPatterns(FileCategory::Model);
    QVERIFY(!models.isEmpty());
    for (const QString& pattern : models)
    {
        QVERIFY2(pattern.startsWith(QStringLiteral("*.")), qPrintable(pattern));
        QCOMPARE(FormatRegistry::categoryOf(pattern.mid(2)), FileCategory::Model);
    }
}

void FormatRegistryTest::exportFormats()
{
    QVERIFY(FormatRegistry::modelExportFormats().contains(QStringLiteral("osgb")));
    QVERIFY(FormatRegistry::modelExportFormats().contains(QStringLiteral("gltf")));
    QVERIFY(FormatRegistry::osgExportFormats().contains(QStringLiteral("osg")));
    QVERIFY(FormatRegistry::assimpExportFormats().contains(QStringLiteral("fbx")));
    QVERIFY(FormatRegistry::imageExportFormats().contains(QStringLiteral("png")));

    // 图片导出格式不应该混入模型格式
    QVERIFY(!FormatRegistry::imageExportFormats().contains(QStringLiteral("osgb")));
}

void FormatRegistryTest::loaderSplit()
{
    // 模型加载分发依赖这张表：OSG / Assimp 必须都有内容，且两边不重复
    const QStringList osg    = FormatRegistry::importExtensionsByLoader(QStringLiteral("OSG"));
    const QStringList assimp = FormatRegistry::importExtensionsByLoader(QStringLiteral("Assimp"));

    QVERIFY(!osg.isEmpty());
    QVERIFY(!assimp.isEmpty());
    QVERIFY(osg.contains(QStringLiteral("osgb")));
    QVERIFY(assimp.contains(QStringLiteral("fbx")));
    QVERIFY(!osg.contains(QStringLiteral("fbx")));
    QVERIFY(!assimp.contains(QStringLiteral("osgb")));

    // 两边并集应等于模型类别全部扩展名
    QStringList merged = osg;
    for (const QString& ext : assimp)
    {
        if (!merged.contains(ext))
            merged << ext;
    }
    merged.sort();
    QCOMPARE(merged, FormatRegistry::importExtensions(FileCategory::Model));
}

void FormatRegistryTest::supportedFilterCoversAllExtensions()
{
    const QString filter = FormatRegistry::allSupportedFilter();
    QVERIFY(!filter.isEmpty());

    for (const QString& ext : FormatRegistry::allExtensions())
    {
        const QString pattern = QStringLiteral("*.") + ext;
        QVERIFY2(filter.contains(pattern), qPrintable(pattern));
    }

    QVERIFY(filter.contains(QStringLiteral(";;")));
}

void FormatRegistryTest::importableFilterCoversModelsAndVectors()
{
    // 导入 = 追加到现有视图：只有模型与矢量有这种语义，图片/栅格必须排除
    const QString filter = FormatRegistry::importableFilter();
    QVERIFY(!filter.isEmpty());
    QVERIFY(filter.startsWith(QStringLiteral("Importable Files")));

    for (const FileCategory category : { FileCategory::Model, FileCategory::Vector })
    {
        const QStringList exts = FormatRegistry::importExtensions(category);
        QVERIFY(!exts.isEmpty());
        for (const QString& ext : exts)
        {
            const QString pattern = QStringLiteral("*.") + ext;
            QVERIFY2(filter.contains(pattern), qPrintable(pattern));
        }
    }

    QVERIFY(!filter.contains(QStringLiteral("*.png")));
    QVERIFY(!filter.contains(QStringLiteral("*.tif")));
    QVERIFY(filter.contains(QStringLiteral(";;")));
}

QTEST_APPLESS_MAIN(FormatRegistryTest)
#include "tst_formatregistry.moc"
