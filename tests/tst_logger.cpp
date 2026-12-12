// 日志落盘器注入：Logger 默认写文件，注入 Sink 后所有级别都走回调，
// 清空回调则恢复默认行为。这样测试与嵌入场景不必碰真实日志文件。
#include <QtTest>

#include <QDir>
#include <QFile>
#include <QStringList>
#include <QTemporaryDir>

#include "core/Logger.h"

class LoggerTest : public QObject
{
    Q_OBJECT

private slots:
    void sinkReceivesAllLevels();
    void clearingSinkRestoresFileLogging();
    void fileLoggingAppendsEveryLine();
};

void LoggerTest::sinkReceivesAllLevels()
{
    QStringList levels;
    QStringList messages;
    Logger::setSink([&levels, &messages](const QString& level, const QString& message) {
        levels.append(level);
        messages.append(message);
    });

    Logger::info(QStringLiteral("hello"));
    Logger::warn(QStringLiteral("careful"));
    Logger::error(QStringLiteral("broken"));

    QCOMPARE(levels, QStringList({ QStringLiteral("INFO"),
                                   QStringLiteral("WARN"),
                                   QStringLiteral("ERROR") }));
    QCOMPARE(messages, QStringList({ QStringLiteral("hello"),
                                     QStringLiteral("careful"),
                                     QStringLiteral("broken") }));

    Logger::setSink(nullptr);
}

void LoggerTest::clearingSinkRestoresFileLogging()
{
    int calls = 0;
    Logger::setSink([&calls](const QString&, const QString&) { ++calls; });
    Logger::info(QStringLiteral("counted"));
    QCOMPARE(calls, 1);

    // 清空后不再回调；未 init() 时没有日志文件，写入被安全忽略
    Logger::setSink(nullptr);
    Logger::info(QStringLiteral("ignored"));
    QCOMPARE(calls, 1);
}

// 文件日志现在是常驻句柄 + 追加写：必须验证 init() 之后的每一条日志
// 都落在同一文件里（而不是只有第一条）。
void LoggerTest::fileLoggingAppendsEveryLine()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    Logger::init(dir.path());
    const QString path = Logger::logFilePath();
    QCOMPARE(path, QDir(dir.path()).filePath(QStringLiteral("PicModelViewer.log")));

    for (int i = 0; i < 50; ++i)
        Logger::info(QStringLiteral("line-%1").arg(i));
    Logger::shutdown();

    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly | QIODevice::Text));
    const QString content = QString::fromUtf8(file.readAll());

    for (int i = 0; i < 50; ++i)
        QVERIFY2(content.contains(QStringLiteral("line-%1").arg(i)), qPrintable(QString::number(i)));

    // 行格式：[时间] [级别] [tid 0x..] 正文
    QVERIFY(content.contains(QStringLiteral("[INFO]")));
    QVERIFY(content.contains(QStringLiteral("[tid 0x")));
}

QTEST_MAIN(LoggerTest)
#include "tst_logger.moc"
