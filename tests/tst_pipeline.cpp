// 端到端管线测试：真实文件 → 加载器 / 转换器 → 结果校验。
// 需要本机测试数据（默认 E:/ModelTestData），缺失时对应用例自动 QSKIP。
#include "core/FormatRegistry.h"
#include "core/GdalInit.h"
#include "core/Logger.h"
#include "converter/ImageConverter.h"
#include "converter/ModelConverter.h"
#include "converter/RasterConverter.h"
#include "converter/VectorConverter.h"
#include "loader/GdalRasterLoader.h"
#include "loader/GdalVectorLoader.h"
#include "loader/ModelLoader.h"

#include <QtTest>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>

#include <cstdio>
#include <cstdlib>

#include <gdal_priv.h>
#include <osgDB/Registry>

#ifdef Q_OS_WIN
#  include <windows.h>
#endif

namespace {

QString dataDir()
{
    const QString env = qEnvironmentVariable("MODELVIEWER_TEST_DATA");
    return env.isEmpty() ? QStringLiteral("E:/ModelTestData") : env;
}

QString samplePath(const QString& fileName)
{
    return QDir(dataDir()).filePath(fileName);
}

qint64 fileSize(const QString& path)
{
    const QFileInfo info(path);
    return info.exists() ? info.size() : -1;
}

// 用 GDAL 现场造一张 64x48 单波段 GeoTIFF，作为栅格管线的输入
QString createGeoTiff(const QString& outDir)
{
    ensureGdalRegistered();

    GDALDriver* driver = GetGDALDriverManager()->GetDriverByName("GTiff");
    if (!driver)
        return QString();

    const QByteArray path = QDir(outDir).filePath(QStringLiteral("sample_raster.tif")).toUtf8();
    GDALDataset* ds = driver->Create(path.constData(), 64, 48, 1, GDT_Byte, nullptr);
    if (!ds)
        return QString();

    double geoTransform[6] = { 100.0, 0.5, 0.0, 40.0, 0.0, -0.5 };
    ds->SetGeoTransform(geoTransform);

    unsigned char row[64];
    for (int y = 0; y < 48; ++y)
    {
        for (int x = 0; x < 64; ++x)
            row[x] = static_cast<unsigned char>((x + y) % 256);
        if (ds->GetRasterBand(1)->RasterIO(GF_Write, 0, y, 64, 1, row, 64, 1,
                                           GDT_Byte, 0, 0) != CE_None)
        {
            GDALClose(ds);
            return QString();
        }
    }

    GDALClose(ds);
    return QString::fromUtf8(path);
}

} // namespace

class PipelineTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();

    void modelFiles_data();
    void modelFiles();

    void vectorFiles_data();
    void vectorFiles();

    void rasterPipeline();

    void imageConversion();
    void modelConversion();
    void vectorConversion();

    void rejectsCorruptedModel();
    void rejectsUnknownExtension();
    void rejectsDracoCompressedGltf();
};

void PipelineTest::initTestCase()
{
    // 让 OSG / Qt 的消息进入 Logger，顺带验证日志落盘可用
    Logger::init(QDir::tempPath() + QStringLiteral("/modelviewer_test_logs"));
    ensureGdalRegistered();

    qInfo("test data dir: %s", qPrintable(QDir::toNativeSeparators(dataDir())));
}

void PipelineTest::cleanupTestCase()
{
    Logger::shutdown();
}

void PipelineTest::modelFiles_data()
{
    QTest::addColumn<QString>("fileName");
    QTest::addColumn<QString>("expectedLoader");

    // OSG 原生可读
    QTest::newRow("osg")    << "cessna.osg"              << "OSG";
    QTest::newRow("ive")    << "cow.ive"                 << "OSG";
    QTest::newRow("obj")    << "box.obj"                 << "OSG";
    QTest::newRow("3ds")    << "CameraRollAnim.3ds"      << "OSG";
    QTest::newRow("stl")    << "3DSMaxExport.STL"        << "OSG";
    QTest::newRow("dxf")    << "issue_2229.dxf"          << "OSG";
    // 当前 OSG 部署没有 DAE 插件，dae 会由 Assimp 接管
    QTest::newRow("dae")    << "anims_with_full_rotations_between_keys.DAE" << "Assimp";
    QTest::newRow("off")    << "Cube.off"                << "Assimp";
    // 需经 Assimp
    QTest::newRow("fbx")    << "box.fbx"                 << "Assimp";
    QTest::newRow("gltf")   << "Cube.gltf"               << "Assimp";
    QTest::newRow("bvh")    << "01_01.bvh"               << "Assimp";
    QTest::newRow("3mf")    << "box.3mf"                 << "Assimp";
}

void PipelineTest::modelFiles()
{
    QFETCH(QString, fileName);
    QFETCH(QString, expectedLoader);

    const QString path = samplePath(fileName);
    if (!QFileInfo::exists(path))
        QSKIP(qPrintable(QStringLiteral("缺少测试数据: %1").arg(path)));

    ModelLoader loader;
    const ModelLoadResult result = loader.loadResult(path);

    QVERIFY2(result.error.isEmpty(), qPrintable(result.error));
    QVERIFY(result.node.valid());
    QVERIFY(FormatRegistry::isModel(path));

    const ModelInfo& info = result.info;
    QVERIFY2(info.vertexCount > 0, qPrintable(fileName));
    QVERIFY2(info.faceCount > 0 || info.meshCount > 0, qPrintable(fileName));
    QCOMPARE(info.fileName, fileName);
    QCOMPARE(info.loaderUsed, expectedLoader);
    QVERIFY(info.fileSize > 0);
}

void PipelineTest::vectorFiles_data()
{
    QTest::addColumn<QString>("fileName");

    QTest::newRow("shp")     << "countries.geo.shp";
    QTest::newRow("geojson") << QString::fromUtf8("上海市_县.geojson");  // 非 ASCII 路径
    QTest::newRow("json")    << "countries.geo.json";
}

void PipelineTest::vectorFiles()
{
    QFETCH(QString, fileName);

    const QString path = samplePath(fileName);
    if (!QFileInfo::exists(path))
        QSKIP(qPrintable(QStringLiteral("缺少测试数据: %1").arg(path)));

    QVERIFY(FormatRegistry::isVector(path));

    QString error;
    const auto data = GdalVectorLoader::load(path, &error);
    QVERIFY2(data != nullptr, qPrintable(error));
    QVERIFY2(data->featureCount > 0, qPrintable(fileName));
    QVERIFY2(data->displayedCount > 0, qPrintable(fileName));
    QVERIFY(!data->geomType.isEmpty());
    QVERIFY(!data->format.isEmpty());
    QVERIFY(data->maxX >= data->minX);
}

void PipelineTest::rasterPipeline()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString tif = createGeoTiff(tmp.path());
    QVERIFY2(!tif.isEmpty(), "GDAL 未能创建测试 GeoTIFF");
    QVERIFY(fileSize(tif) > 0);
    QVERIFY(FormatRegistry::isRaster(tif));

    // 1) 加载
    GdalRasterMeta meta;
    QString error;
    osg::ref_ptr<osg::Image> image = GdalRasterLoader::load(tif, &meta, &error);
    QVERIFY2(image.valid(), qPrintable(error));
    QCOMPARE(image->s(), 64);
    QCOMPARE(image->t(), 48);
    QCOMPARE(meta.width, 64);
    QCOMPARE(meta.height, 48);
    QCOMPARE(meta.bandCount, 1);
    QVERIFY(meta.pixelSizeX > 0.0);
    QVERIFY(!meta.dataType.isEmpty());

    // 2) 转换为 PNG
    const QString png = QDir(tmp.path()).filePath(QStringLiteral("raster_out.png"));
    const QString convError = RasterConverter::convertFile(tif, QStringLiteral("png"), png);
    QVERIFY2(convError.isEmpty(), qPrintable(convError));
    QVERIFY(fileSize(png) > 0);
    QVERIFY(!QImage(png).isNull());
}

void PipelineTest::imageConversion()
{
    const QString jpg = samplePath(QStringLiteral("axe.jpg"));
    if (!QFileInfo::exists(jpg))
        QSKIP("缺少测试数据: axe.jpg");

    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString png = QDir(tmp.path()).filePath(QStringLiteral("image_out.png"));
    const QString err = ImageConverter::convertFile(jpg, QStringLiteral("png"), png);
    QVERIFY2(err.isEmpty(), qPrintable(err));

    const QImage converted(png);
    QVERIFY(!converted.isNull());
    QCOMPARE(converted, QImage(jpg));
}

void PipelineTest::modelConversion()
{
    const QString obj = samplePath(QStringLiteral("box.obj"));
    if (!QFileInfo::exists(obj))
        QSKIP("缺少测试数据: box.obj");

    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    // obj -> osgb（OSG 写盘路径），再回读校验
    const QString osgb = QDir(tmp.path()).filePath(QStringLiteral("model_out.osgb"));
    const QString err = ModelConverter::convertFile(obj, QStringLiteral("osgb"), osgb);
    QVERIFY2(err.isEmpty(), qPrintable(err));
    QVERIFY(fileSize(osgb) > 0);

    ModelLoader loader;
    const ModelLoadResult roundTrip = loader.loadResult(osgb);
    QVERIFY2(roundTrip.error.isEmpty(), qPrintable(roundTrip.error));
    QVERIFY(roundTrip.node.valid());
    QVERIFY(roundTrip.info.vertexCount > 0);

    // obj -> gltf（经 Assimp 导出路径）
    const QString gltf = QDir(tmp.path()).filePath(QStringLiteral("model_out.gltf"));
    const QString gltfErr = ModelConverter::convertFile(obj, QStringLiteral("gltf"), gltf);
    QVERIFY2(gltfErr.isEmpty(), qPrintable(gltfErr));
    QVERIFY(fileSize(gltf) > 0);
}

void PipelineTest::vectorConversion()
{
    const QString shp = samplePath(QStringLiteral("countries.geo.shp"));
    if (!QFileInfo::exists(shp))
        QSKIP("缺少测试数据: countries.geo.shp");

    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString geojson = QDir(tmp.path()).filePath(QStringLiteral("vector_out.geojson"));
    const QString err = VectorConverter::convertFile(shp, QStringLiteral("geojson"), geojson);
    QVERIFY2(err.isEmpty(), qPrintable(err));
    QVERIFY(fileSize(geojson) > 0);

    QString loadError;
    const auto data = GdalVectorLoader::load(geojson, &loadError);
    QVERIFY2(data != nullptr, qPrintable(loadError));
    QVERIFY(data->featureCount > 0);
}

void PipelineTest::rejectsCorruptedModel()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString garbage = QDir(tmp.path()).filePath(QStringLiteral("broken.osg"));
    QFile file(garbage);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("this is definitely not a valid osg file\n");
    file.close();

    ModelLoader loader;
    const ModelLoadResult result = loader.loadResult(garbage);
    QVERIFY(!result.node.valid());
    QVERIFY(!result.error.isEmpty());

    // 不存在的文件同样应返回错误而不是崩溃
    const ModelLoadResult missing = loader.loadResult(QDir(tmp.path()).filePath("no_such.fbx"));
    QVERIFY(!missing.node.valid());
    QVERIFY(!missing.error.isEmpty());
}

void PipelineTest::rejectsUnknownExtension()
{
    QTemporaryDir tmp;
    QVERIFY(tmp.isValid());

    const QString text = QDir(tmp.path()).filePath(QStringLiteral("notes.txt"));
    QFile file(text);
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write("hello\n");
    file.close();

    QVERIFY(!FormatRegistry::isSupported(text));
    QCOMPARE(FormatRegistry::categoryOf(text), FileCategory::Unknown);

    ModelLoader loader;
    const ModelLoadResult result = loader.loadResult(text);
    QVERIFY(!result.node.valid());
    QVERIFY(!result.error.isEmpty());
}

// 已知限制：Assimp 不支持 Draco 网格压缩，这类 glTF 应返回错误而不是崩溃。
void PipelineTest::rejectsDracoCompressedGltf()
{
    const QString gltf = samplePath(QStringLiteral("2CylinderEngine.gltf"));
    if (!QFileInfo::exists(gltf))
        QSKIP("缺少测试数据: 2CylinderEngine.gltf");

    ModelLoader loader;
    const ModelLoadResult result = loader.loadResult(gltf);
    QVERIFY(!result.node.valid());
    QVERIFY(!result.error.isEmpty());
}

// 注意：osgDB 的进程级单例（Registry / 对象缓存）与 GDAL 的驱动管理器都应
// 在 DLL 卸载前主动销毁；否则缓存中的节点会与已销毁的 osg::Observer 产生
// 野指针，GDAL 也会在 VSIFileManager 析构时访问空指针。
// 即使做了上述清理，本机 OSG 3.6.5 的静态析构仍有偶发访问违例，因此测试进程
// 最后直接 TerminateProcess 结束（不执行 DLL detach），避免 ctest 误报 SEGFAULT。
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    PipelineTest tc;
    const int rc = QTest::qExec(&tc, argc, argv);

    osgDB::Registry::instance(true);
    shutdownGdal();

    std::fflush(stdout);
    std::fflush(stderr);

#ifdef Q_OS_WIN
    ::TerminateProcess(::GetCurrentProcess(), static_cast<UINT>(rc));
#endif
    return rc;
}

#include "tst_pipeline.moc"
