#include "core/PathUtils.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

class PathUtilsTest : public QObject
{
    Q_OBJECT

private slots:
    void outputPathKeepsBaseName();
    void outputPathHandlesExtensionlessInput();
    void ensureParentDirectoryCreatesTree();
    void asciiDetection();
    void encodingConversions();
};

void PathUtilsTest::outputPathKeepsBaseName()
{
    const QString out = PathUtils::outputPathFor(QStringLiteral("D:/src/model.v1.obj"),
                                                 QStringLiteral("D:/out"),
                                                 QStringLiteral("osgb"));
    QCOMPARE(QDir::cleanPath(out), QStringLiteral("D:/out/model.v1.osgb"));
}

void PathUtilsTest::outputPathHandlesExtensionlessInput()
{
    const QString out = PathUtils::outputPathFor(QStringLiteral("D:/src/README"),
                                                 QStringLiteral("D:/out/"),
                                                 QStringLiteral(".PNG"));
    QVERIFY(out.endsWith(QStringLiteral("README.png"), Qt::CaseInsensitive));
}

void PathUtilsTest::ensureParentDirectoryCreatesTree()
{
    QTemporaryDir temp;
    QVERIFY(temp.isValid());

    const QString nested = QDir(temp.path()).filePath(QStringLiteral("a/b/c/file.txt"));
    QVERIFY(PathUtils::ensureParentDirectory(nested));
    QVERIFY(QDir(QDir(temp.path()).filePath(QStringLiteral("a/b/c"))).exists());
}

void PathUtilsTest::asciiDetection()
{
    QVERIFY(!PathUtils::containsNonAscii(QStringLiteral("D:/models/plain.obj")));
    QVERIFY(PathUtils::containsNonAscii(QString::fromUtf8("D:/模型/示例.obj")));
}

void PathUtilsTest::encodingConversions()
{
    const QString text = QString::fromUtf8("中文路径");

    const std::string utf8 = PathUtils::toUtf8(text);
    QCOMPARE(QString::fromUtf8(utf8.c_str()), text);

    const std::string local = PathUtils::toLocal8Bit(text);
    QCOMPARE(QString::fromLocal8Bit(local.c_str()), text);
}

QTEST_APPLESS_MAIN(PathUtilsTest)
#include "tst_pathutils.moc"
