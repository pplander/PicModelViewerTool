#include "core/SettingsService.h"

#include <QtTest>

// 注意：这些用例会写入真实的用户配置，因此每个用例结束都把原值写回。
class SettingsServiceTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void recentFilesRoundTrip();
    void themeRoundTrip();
    void lastDirectoryRoundTrip();

private:
    QStringList m_originalRecent;
    int         m_originalTheme = 0;
    QString     m_originalDir;
    static const char* const kDirKey;
};

const char* const SettingsServiceTest::kDirKey = "unit-test";

void SettingsServiceTest::initTestCase()
{
    SettingsService::initialize();
    m_originalRecent = SettingsService::recentFiles();
    m_originalTheme  = SettingsService::theme();
    m_originalDir    = SettingsService::lastDirectory(QString::fromLatin1(kDirKey));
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

QTEST_APPLESS_MAIN(SettingsServiceTest)
#include "tst_settingsservice.moc"
