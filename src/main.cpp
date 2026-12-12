#include <QApplication>
#include <QIcon>
#include <QSettings>
#include <QSurfaceFormat>

#include "core/GdalInit.h"
#include "core/I18nManager.h"
#include "core/Logger.h"
#include "core/SettingsService.h"
#include "ui/MainWindow.h"
#include "ui/WindowChrome.h"

#include <osgDB/Registry>

#include <cstdio>

#ifdef Q_OS_WIN
#  include <windows.h>
#endif

#ifndef MODELVIEWER_VERSION
// 版本号唯一来源是 CMakeLists.txt 里的 project(VERSION)；缺失说明构建系统
// 没有正确传递定义，宁可编译失败也不要在源码里留一份会过期的副本。
#  error "MODELVIEWER_VERSION must be provided by the build system"
#endif

int main(int argc, char* argv[])
{
    // Set OpenGL format before creating QApplication
    QSurfaceFormat format;
    format.setVersion(2, 1);
    format.setProfile(QSurfaceFormat::CompatibilityProfile);
    format.setRenderableType(QSurfaceFormat::OpenGL);
    format.setSamples(4);
    format.setDepthBufferSize(24);
    format.setStencilBufferSize(8);
    format.setSwapInterval(1);
    QSurfaceFormat::setDefaultFormat(format);

    int exitCode = 0;

    // QApplication 放在作用域里，保证进程结束前 Qt 侧清理已经完整执行
    {
        QApplication app(argc, argv);

        // 应用信息（组织名/应用名由 SettingsService 统一设置，保证 QSettings 路径兼容）
        QApplication::setApplicationVersion(QStringLiteral(MODELVIEWER_VERSION));
        SettingsService::initialize();
        QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/app-icon.svg")));

        // 所有顶层窗口（主窗口、格式转换等对话框）的标题栏跟随主题
        app.installEventFilter(new WindowChrome::TitleBarThemeFilter(&app));

        // 统一日志：Qt 消息 + OSG notify 落盘，便于事后排查崩溃/加载失败
        // 目录取用户在偏好设置里指定的值，空则用系统临时目录下的默认位置
        Logger::init(SettingsService::logDirectory());

        // OSG 插件与 GDAL/PROJ 数据目录：均位于可执行文件同级目录
        const QString appDir = QCoreApplication::applicationDirPath();
        qputenv("OSG_LIBRARY_PATH", appDir.toUtf8().constData());
        qputenv("GDAL_DATA", (appDir + "/gdal-data").toUtf8().constData());
        qputenv("PROJ_LIB", (appDir + "/proj-data").toUtf8().constData());

        // Initialize i18n with system language (default Chinese)
        const I18nManager::Language lang = I18nManager::systemLanguage();
        I18nManager::instance().setLanguage(lang);

        {
            MainWindow window;
            window.show();

            // 命令行传入的文件路径必须用 Qt 解析好的参数：Windows 的 argv[]
            // 是 ANSI 字节，Qt6 的 fromLocal8Bit 会按 UTF-8 解码，中文路径会被破坏。
            const QStringList args = QCoreApplication::arguments();
            if (args.size() > 1)
                window.loadModel(args.at(1));

            exitCode = app.exec();
        }

        Logger::shutdown();

        // 第三方库的进程级单例必须在 DLL 卸载前主动销毁：
        // 若留给静态析构阶段，OSG 会在观察者集合中遇到野指针，
        // GDAL 会在 VSIFileManager 析构时访问空指针。
        osgDB::Registry::instance(true);
        shutdownGdal();
    }

    std::fflush(stdout);
    std::fflush(stderr);

#ifdef Q_OS_WIN
    // 窗口已关闭、Qt 与上述单例都已清理完毕，但本机 OSG 3.6.5 / GDAL 在
    // DLL 卸载（DllMain → 静态析构）阶段仍有第三方缺陷，会让进程以
    // 0xC0000005 结束（普通启动能看到“已停止工作”）。这里直接结束进程，
    // 跳过无法控制的 detach 流程；正常关闭窗口的退出码仍然是 0。
    // 设置环境变量 PICMODELVIEWER_NORMAL_EXIT=1 可跳过这一步，用于验证
    // 第三方缺陷是否已修复（退出时若崩溃需要把该开关关掉）。
    if (qEnvironmentVariableIsEmpty("PICMODELVIEWER_NORMAL_EXIT"))
        ::TerminateProcess(::GetCurrentProcess(), static_cast<UINT>(exitCode));
#endif

    return exitCode;
}
