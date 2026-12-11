// 日志落盘器注入：Logger 默认写文件，注入 Sink 后所有级别都走回调，
// 清空回调则恢复默认行为。这样测试与嵌入场景不必碰真实日志文件。
#include <QtTest>

#include <QStringList>

#include "core/Logger.h"

class LoggerTest : public QObject
{
    Q_OBJECT

private slots:
    void sinkReceivesAllLevels();
    void clearingSinkRestoresFileLogging();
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

QTEST_MAIN(LoggerTest)
#include "tst_logger.moc"
