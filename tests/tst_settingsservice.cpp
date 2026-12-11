#include "core/SettingsService.h"

#include <QtTest>

// 注意：这些用例会写入真实的用户配置，因此每个用例结束都把原值写回。
class SettingsServiceTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void recentFilesRoundTrip();
    void themeRoundTrip();
    void lastDirectoryRoundTrip();
    void undoLimitClamped();
    void maxRecentFilesClamped();
    void logDirectoryAndOnDemandRendering();

private:
    QStringList m_originalRecent;
    int         m_originalTheme = 0;
    QString     m_originalDir;
    int         m_originalUndoLimit = 100;
    int         m_originalMaxRecent = 10;
    QString     m_originalLogDir;
    bool        m_originalOnDemand = true;
    static const char* const kDirKey;
};

const char* const SettingsServiceTest::kDirKey = "unit-test";

void SettingsServiceTest::initTestCase()
{
    SettingsService::initialize();
    m_originalRecent = SettingsService::recentFiles();
    m_originalTheme  = SettingsService::theme();
    m_originalDir    = SettingsService::lastDirectory(QString::fromLatin1(kDirKey));
    m_originalUndoLimit = SettingsService::undoLimit();
    m_originalMaxRecent = SettingsService::maxRecentFiles();
    m_originalLogDir    = SettingsService::logDirectory();
    m_originalOnDemand  = SettingsService::onDemandRendering();
}

void SettingsServiceTest::cleanupTestCase()
{
    // 全部恢复原值，避免测试影响用户真实配置
    SettingsService::setUndoLimit(m_originalUndoLimit);
    SettingsService::setMaxRecentFiles(m_originalMaxRecent);
    SettingsService::setLogDirectory(m_originalLogDir);
    SettingsService::setOnDemandRendering(m_originalOnDemand);
}

void SettingsServiceTest::recentFilesRoundTrip()
{
    const QStringList probe = { QStringLiteral("D:/a/one.obj"), QStringLiteral("D:/b/two.fbx") };
    SettingsService::setRecentFiles(probe);
    QCOMPARE(SettingsService::recentFiles(), probe);

    SettingsService::setRecentFiles(m_originalRecent);
    QCOMPARE(SettingsService::recentFiles(), m_originalRecent);
}

void SettingsServiceTest::themeRoundTrip()
{
    SettingsService::setTheme(3);
    QCOMPARE(SettingsService::theme(), 3);

    SettingsService::setTheme(m_originalTheme);
    QCOMPARE(SettingsService::theme(), m_originalTheme);
}

void SettingsServiceTest::lastDirectoryRoundTrip()
{
    const QString kind = QString::fromLatin1(kDirKey);
    const QString dir  = QStringLiteral("D:/unit/test/dir");

    SettingsService::setLastDirectory(kind, dir);
    QCOMPARE(SettingsService::lastDirectory(kind), dir);

    // 空串等价于清除记忆
    SettingsService::setLastDirectory(kind, QString());
    QVERIFY(SettingsService::lastDirectory(kind).isEmpty());

    // 恢复原值（原值为空时同样是清除）
    SettingsService::setLastDirectory(kind, m_originalDir);
    QCOMPARE(SettingsService::lastDirectory(kind), m_originalDir);
}

void SettingsServiceTest::undoLimitClamped()
{
    SettingsService::setUndoLimit(80);
    QCOMPARE(SettingsService::undoLimit(), 80);

    // 越界值被夹到合法区间：下限 5、上限 1000
    SettingsService::setUndoLimit(1);
    QCOMPARE(SettingsService::undoLimit(), 5);
    SettingsService::setUndoLimit(99999);
    QCOMPARE(SettingsService::undoLimit(), 1000);
}

void SettingsServiceTest::maxRecentFilesClamped()
{
    SettingsService::setMaxRecentFiles(3);
    QCOMPARE(SettingsService::maxRecentFiles(), 3);

    SettingsService::setMaxRecentFiles(-5);
    QCOMPARE(SettingsService::maxRecentFiles(), 0);   // 0 = 不记录
    SettingsService::setMaxRecentFiles(500);
    QCOMPARE(SettingsService::maxRecentFiles(), 50);
}

void SettingsServiceTest::logDirectoryAndOnDemandRendering()
{
    SettingsService::setLogDirectory(QStringLiteral("D:/unit/logs"));
    QCOMPARE(SettingsService::logDirectory(), QStringLiteral("D:/unit/logs"));

    SettingsService::setLogDirectory(QString());
    QVERIFY(SettingsService::logDirectory().isEmpty());

    SettingsService::setOnDemandRendering(false);
    QCOMPARE(SettingsService::onDemandRendering(), false);
    SettingsService::setOnDemandRendering(true);
    QCOMPARE(SettingsService::onDemandRendering(), true);
}

QTEST_APPLESS_MAIN(SettingsServiceTest)
#include "tst_settingsservice.moc"
