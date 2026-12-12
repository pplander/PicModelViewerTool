#include "converter/ModelConverter.h"
#include "core/PathUtils.h"

#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

#include <osg/Geode>
#include <osg/Geometry>
#include <osgDB/ReadFile>
#include <osgDB/WriteFile>

// 场景导出能力：格式枚举来自运行时的 OSG 插件与 Assimp 导出器，
// 并且每个枚举出来的格式都必须能真的写出文件。
class ModelConverterTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void osgFormatsFollowInstalledPlugins();
    void assimpFormatsComeFromExporter();
    void sceneExportFilterListsRuntimeFormats();
    void exportNodeWritesEveryReportedFormat();
    void exportNodeHandlesNonAsciiPath();

private:
    static osg::ref_ptr<osg::Node> makeTriangle();
};

osg::ref_ptr<osg::Node> ModelConverterTest::makeTriangle()
{
    osg::ref_ptr<osg::Geometry> geometry = new osg::Geometry;

    osg::ref_ptr<osg::Vec3Array> vertices = new osg::Vec3Array;
    vertices->push_back(osg::Vec3(0.0f, 0.0f, 0.0f));
    vertices->push_back(osg::Vec3(1.0f, 0.0f, 0.0f));
    vertices->push_back(osg::Vec3(0.0f, 1.0f, 0.0f));
    geometry->setVertexArray(vertices.get());

    // osgjs 写出器要求法线数等于顶点数（不接受 BIND_OVERALL），这里用逐顶点
    osg::ref_ptr<osg::Vec3Array> normals = new osg::Vec3Array;
    normals->push_back(osg::Vec3(0.0f, 0.0f, 1.0f));
    normals->push_back(osg::Vec3(0.0f, 0.0f, 1.0f));
    normals->push_back(osg::Vec3(0.0f, 0.0f, 1.0f));
    geometry->setNormalArray(normals.get(), osg::Array::BIND_PER_VERTEX);

    geometry->addPrimitiveSet(new osg::DrawArrays(GL_TRIANGLES, 0, 3));

    osg::ref_ptr<osg::Geode> geode = new osg::Geode;
    geode->addDrawable(geometry.get());
    return geode.release();
}

void ModelConverterTest::initTestCase()
{
    // 导出失败排查时先看这两行：它们就是对话框里实际列出的格式
    qInfo("OSG writable  : %s", qPrintable(ModelConverter::getOSGExportFormats().join(QLatin1Char(' '))));
    qInfo("Assimp export : %s", qPrintable(ModelConverter::getAssimpExportFormats().join(QLatin1Char(' '))));
}

void ModelConverterTest::osgFormatsFollowInstalledPlugins()
{
    const QStringList formats = ModelConverter::getOSGExportFormats();
    QVERIFY(!formats.isEmpty());

    // osgb/osgt/osg 由同一个 osg 插件提供，ive 是独立插件，都随项目发布
    QVERIFY(formats.contains(QStringLiteral("osg")));
    QVERIFY(formats.contains(QStringLiteral("osgb")));
    QVERIFY(formats.contains(QStringLiteral("osgt")));
    QVERIFY(formats.contains(QStringLiteral("ive")));

    for (const QString& format : formats)
    {
        QCOMPARE(format, format.toLower());
        QVERIFY2(ModelConverter::isOSGExportFormat(format), qPrintable(format));
    }
}

void ModelConverterTest::assimpFormatsComeFromExporter()
{
    const QStringList formats = ModelConverter::getAssimpExportFormats();
    QVERIFY(!formats.isEmpty());

    // obj/dae 是 Assimp 默认编入的导出器，不依赖可选特性
    QVERIFY(formats.contains(QStringLiteral("obj")));
    QVERIFY(formats.contains(QStringLiteral("dae")));

    // 同一扩展名可能有多个导出器（gltf/gltf2），枚举结果必须去重且小写
    QSet<QString> unique;
    for (const QString& format : formats)
    {
        QCOMPARE(format, format.toLower());
        QVERIFY2(!unique.contains(format), qPrintable(format));
        unique.insert(format);
    }
    QCOMPARE(unique.size(), formats.size());
}

void ModelConverterTest::sceneExportFilterListsRuntimeFormats()
{
    const QString filter = ModelConverter::sceneExportFilter();
    QVERIFY(filter.contains(QStringLiteral("*.osgb")));
    QVERIFY(filter.contains(QStringLiteral("*.obj")));
    QVERIFY(filter.contains(QStringLiteral("All Files (*)")));

    // 分组结构：OSG 一组、Assimp 一组、All Files
    const QStringList items = filter.split(QStringLiteral(";;"), Qt::SkipEmptyParts);
    QCOMPARE(items.size(), 3);
    QVERIFY(items.first().startsWith(QStringLiteral("OSG")));
}

void ModelConverterTest::exportNodeWritesEveryReportedFormat()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const osg::ref_ptr<osg::Node> node = makeTriangle();

    QStringList targets = ModelConverter::getOSGExportFormats();
    targets += ModelConverter::getAssimpExportFormats();

    for (const QString& format : targets)
    {
        // 场景导出统一入口：不需要调用方区分走了哪个后端
        const QString path = dir.filePath(QStringLiteral("tri.") + format);
        const QString error = ModelConverter::exportNode(node.get(), path);
        QVERIFY2(error.isEmpty(), qPrintable(format + QStringLiteral(": ") + error));
        QVERIFY2(QFileInfo(path).size() > 0, qPrintable(format));
    }
}

// 中文路径验证：先确定本机 osgDB 到底按哪种编码打开文件（UTF-8 还是本地
// ANSI），再验证场景导出在该路径上可用。编码假定错了不会报“编码错误”，
// 只会表现为“文件不存在”/“write error”。
void ModelConverterTest::exportNodeHandlesNonAsciiPath()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    const QString unicodeDir = dir.filePath(QStringLiteral("中文目录"));
    QVERIFY(QDir().mkpath(unicodeDir));

    const osg::ref_ptr<osg::Node> node = makeTriangle();

    const QString utf8Path  = unicodeDir + QStringLiteral("/utf8_三角形.osgt");
    const QString localPath = unicodeDir + QStringLiteral("/local_三角形.osgt");

    const bool wroteUtf8  = osgDB::writeNodeFile(*node, PathUtils::toUtf8(utf8Path));
    const osg::ref_ptr<osg::Node> readUtf8Node  = osgDB::readNodeFile(PathUtils::toUtf8(utf8Path));
    const bool wroteLocal = osgDB::writeNodeFile(*node, PathUtils::toLocal8Bit(localPath));
    const osg::ref_ptr<osg::Node> readLocalNode = osgDB::readNodeFile(PathUtils::toLocal8Bit(localPath));

    const bool readUtf8  = readUtf8Node.valid();
    const bool readLocal = readLocalNode.valid();

    qInfo("osgDB utf8  : write=%d read=%d", int(wroteUtf8), int(readUtf8));
    qInfo("osgDB local : write=%d read=%d", int(wroteLocal), int(readLocal));

    // 本机 osgDB 用本地编码（ANSI/GBK）打开文件。这条断言把事实固定下来：
    // 谁把 OSG 路径改回 toUtf8，中文路径会立刻又变成“文件不存在”。
    QVERIFY2(wroteLocal && readLocal, "osgDB 应能用本地编码处理中文路径");
    Q_UNUSED(wroteUtf8);
    Q_UNUSED(readUtf8);

    // 场景导出入口在这条路径上必须成功（内部允许走 ASCII 临时文件中转）
    const QString scenePath = unicodeDir + QStringLiteral("/三角形.osgt");
    const QString error     = ModelConverter::exportNode(node.get(), scenePath);
    QVERIFY2(error.isEmpty(), qPrintable(error));
    QVERIFY(QFileInfo(scenePath).size() > 0);
}

QTEST_MAIN(ModelConverterTest)
#include "tst_modelconverter.moc"