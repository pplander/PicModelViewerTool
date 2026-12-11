#include "core/Logger.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QTextStream>
#include <QThread>

#include <osg/Notify>
#include <osg/ref_ptr>

#include <atomic>
#include <cstdio>

namespace {

QMutex            s_mutex;
QString           s_filePath;
QtMessageHandler  s_prevQtHandler   = nullptr;
bool              s_installed       = false;
std::atomic<bool> s_fatalOsgIssue{ false };
Logger::Sink      s_sink;

constexpr qint64 kMaxLogBytes = 8 * 1024 * 1024;

// 判断一条 OSG 警告是否意味着场景不可用（残缺文件 / 不兼容格式）
bool isFatalOsgMessage(const char* message)
{
    if (!message)
        return false;
    const QByteArray msg(message);
    return msg.contains("osgAnimation") || msg.contains("Old osgAnimation file format");
}

osg::NotifySeverity toSeverity(int value)
{
    if (value < 0)            return osg::ALWAYS;
    if (value > osg::DEBUG_FP) return osg::DEBUG_FP;
    return static_cast<osg::NotifySeverity>(value);
}

const char* severityName(osg::NotifySeverity severity)
{
    switch (severity)
    {
    case osg::ALWAYS:     return "OSG-ALWAYS";
    case osg::FATAL:      return "OSG-FATAL";
    case osg::WARN:       return "OSG-WARN";
    case osg::NOTICE:     return "OSG-NOTICE";
    case osg::INFO:       return "OSG-INFO";
    case osg::DEBUG_INFO: return "OSG-DEBUG";
    default:              return "OSG-TRACE";
    }
}

// 把 OSG 通知桥接进统一日志
class OsgLogHandler : public osg::NotifyHandler
{
public:
    void notify(osg::NotifySeverity severity, const char* message) override
    {
        Logger::osgNotify(static_cast<int>(severity), message);
    }
};

osg::ref_ptr<OsgLogHandler> s_osgHandler;
osg::NotifyHandler*         s_prevOsgHandler = nullptr;

// Qt 消息 -> 日志文件；Warning 及以上同时输出到 stderr
void qtMessageHandler(QtMsgType type, const QMessageLogContext& context, const QString& message)
{
    const char* level = "INFO";
    switch (type)
    {
    case QtDebugMsg:    level = "DEBUG";   break;
    case QtInfoMsg:     level = "INFO";    break;
    case QtWarningMsg:  level = "WARN";    break;
    case QtCriticalMsg: level = "ERROR";   break;
    case QtFatalMsg:    level = "FATAL";   break;
    }

    QString line = message;
    if (context.file && context.line > 0)
        line = QStringLiteral("%1 (%2:%3)").arg(message, QString::fromUtf8(context.file)).arg(context.line);

    if (type >= QtWarningMsg)
        std::fputs((QStringLiteral("[%1] %2\n").arg(QString::fromUtf8(level), line)).toUtf8().constData(), stderr);

    switch (type)
    {
    case QtWarningMsg:  Logger::warn(line);  break;
    case QtCriticalMsg:
    case QtFatalMsg:    Logger::error(line); break;
    default:            Logger::info(line);  break;
    }
}

void rotateIfNeeded(const QString& path)
{
    QFileInfo info(path);
    if (!info.exists() || info.size() < kMaxLogBytes)
        return;

    const QString previous = path + QStringLiteral(".1");
    QFile::remove(previous);
    QFile::rename(path, previous);
}

} // namespace

// ---------------------------------------------------------------------------

void Logger::init(const QString& logDir)
{
    if (s_installed)
        return;

    QString dir = logDir;
    if (dir.isEmpty())
    {
        dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (dir.isEmpty())
            dir = QDir::tempPath();
        dir += QStringLiteral("/logs");
    }
    QDir().mkpath(dir);

    s_filePath = QDir(dir).filePath(QStringLiteral("PicModelViewer.log"));
    rotateIfNeeded(s_filePath);

    s_prevQtHandler = qInstallMessageHandler(qtMessageHandler);

    if (!s_osgHandler.valid())
        s_osgHandler = new OsgLogHandler;
    s_prevOsgHandler = osg::getNotifyHandler();
    osg::setNotifyHandler(s_osgHandler.get());

    s_installed = true;
    info(QStringLiteral("---- application started ----"));
    info(QStringLiteral("log file: %1").arg(s_filePath));
}

void Logger::shutdown()
{
    if (!s_installed)
        return;

    info(QStringLiteral("---- application stopped ----"));

    osg::setNotifyHandler(s_prevOsgHandler);
    s_prevOsgHandler = nullptr;

    // 必须在 osg.dll 仍存活时释放：若留给静态析构阶段，
    // 会出现“dll 卸载后再析构 osg::Referenced”而崩溃。
    s_osgHandler = nullptr;

    qInstallMessageHandler(s_prevQtHandler);
    s_prevQtHandler = nullptr;

    s_installed = false;
}

QString Logger::logFilePath()
{
    return s_filePath;
}

void Logger::setSink(Sink sink)
{
    QMutexLocker lock(&s_mutex);
    s_sink = std::move(sink);
}

void Logger::writeLine(const char* level, const QString& message)
{
    // 注入的落盘器在锁外调用：它自己也可能写日志（或弹窗），
    // 持锁回调会直接死锁。
    Sink sink;
    {
        QMutexLocker lock(&s_mutex);
        sink = s_sink;
    }
    if (sink)
    {
        sink(QString::fromUtf8(level), message);
        return;
    }

    QMutexLocker lock(&s_mutex);

    if (s_filePath.isEmpty())
        return;

    QFile file(s_filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
        return;

    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);
    stream << QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz"))
           << " [" << level << "]"
           << " [tid 0x" << QString::number(reinterpret_cast<quintptr>(QThread::currentThreadId()), 16) << "] "
           << message << '\n';
}

void Logger::info(const QString& message)
{
    writeLine("INFO", message);
}

void Logger::warn(const QString& message)
{
    writeLine("WARN", message);
}

void Logger::error(const QString& message)
{
    writeLine("ERROR", message);
}

bool Logger::fatalOsgIssueDetected()
{
    return s_fatalOsgIssue.load();
}

void Logger::clearFatalOsgIssue()
{
    s_fatalOsgIssue.store(false);
}

void Logger::osgNotify(int severity, const char* message)
{
    if (!message)
        return;

    const osg::NotifySeverity level = toSeverity(severity);
    const QString text = QString::fromUtf8(message).trimmed();
    if (text.isEmpty())
        return;

    if (level <= osg::WARN && isFatalOsgMessage(message))
        s_fatalOsgIssue.store(true);

    writeLine(severityName(level), text);
}
