#include "core/Logger.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMutex>
#include <QMutexLocker>
#include <QStandardPaths>
#include <QThread>

#include <osg/Notify>
#include <osg/ref_ptr>

#include <atomic>
#include <cstdio>

namespace {

QMutex            s_mutex;
QString           s_filePath;
QFile*            s_file           = nullptr;   // 常驻句柄，避免每行 open/close
qint64            s_writtenBytes   = 0;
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

// OSG 的消息里混有两种编码：场景字符串是 UTF-8，而拼进去的文件路径是
// osgDB 用的本地编码（ANSI）。先按 UTF-8 解，出现替换字符再退回本地编码，
// 否则中文路径在日志里会显示成“涓枃鐩綍”这种乱码。
QString decodeOsgText(const char* message)
{
    const QByteArray raw(message);
    QString          text = QString::fromUtf8(raw);
    if (text.contains(QChar(0xFFFD)))
        text = QString::fromLocal8Bit(raw);
    return text;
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

// 关闭当前句柄（如有）并以追加方式重新打开 path。失败时 s_file 保持空，
// 后续写入直接丢弃——日志不可用不能影响主流程。
bool openLogFile(const QString& path)
{
    if (s_file)
    {
        s_file->flush();
        s_file->close();
        delete s_file;
        s_file = nullptr;
    }

    auto* file = new QFile(path);
    if (!file->open(QIODevice::WriteOnly | QIODevice::Append | QIODevice::Text))
    {
        delete file;
        s_writtenBytes = 0;
        return false;
    }

    s_file         = file;
    s_writtenBytes = file->size();
    return true;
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

    // 用户指定的目录可能不可写（只读介质 / 权限不足），退回系统临时目录；
    // 两者都不可用时宁可不要文件日志，也不能让启动就崩。
    if (!QDir().mkpath(dir) && !QDir(dir).exists())
    {
        const QString fallback = QDir::tempPath() + QStringLiteral("/PicModelViewer/logs");
        if (QDir().mkpath(fallback) || QDir(fallback).exists())
        {
            dir = fallback;
        }
        else
        {
            std::fputs("Logger: no writable log directory, file logging disabled\n", stderr);
            dir.clear();
        }
    }

    if (dir.isEmpty())
        s_filePath.clear();
    else
        s_filePath = QDir(dir).filePath(QStringLiteral("PicModelViewer.log"));
    rotateIfNeeded(s_filePath);
    if (!s_filePath.isEmpty())
        openLogFile(s_filePath);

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

    {
        QMutexLocker lock(&s_mutex);
        if (s_file)
        {
            s_file->flush();
            s_file->close();
            delete s_file;
            s_file = nullptr;
        }
        s_writtenBytes = 0;
    }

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

    if (!s_file && !openLogFile(s_filePath))
        return;

    const QString line =
        QStringLiteral("%1 [%2] [tid 0x%3] %4\n")
            .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss.zzz")),
                 QString::fromLatin1(level),
                 QString::number(reinterpret_cast<quintptr>(QThread::currentThreadId()), 16),
                 message);
    const QByteArray bytes = line.toUtf8();

    // 写失败（磁盘满 / 句柄失效）：关掉句柄，下次写入时重新打开，
    // 否则日志会从此静默丢失且不自知。
    if (s_file->write(bytes) < 0)
    {
        s_file->close();
        delete s_file;
        s_file = nullptr;
        return;
    }
    s_writtenBytes += bytes.size();

    // 运行期轮转：句柄无法处理已打开文件的重命名，先关、再改名、再重开。
    if (s_writtenBytes >= kMaxLogBytes)
    {
        s_file->flush();
        s_file->close();
        delete s_file;
        s_file = nullptr;

        rotateIfNeeded(s_filePath);
        openLogFile(s_filePath);
    }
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
    const QString text = decodeOsgText(message).trimmed();
    if (text.isEmpty())
        return;

    if (level <= osg::WARN && isFatalOsgMessage(message))
        s_fatalOsgIssue.store(true);

    writeLine(severityName(level), text);
}
