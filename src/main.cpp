#include <QApplication>
#include <QIcon>
#include <QSettings>
#include <QSurfaceFormat>

#include "core/I18nManager.h"
#include "core/Logger.h"
#include "core/SettingsService.h"
#include "ui/MainWindow.h"

#ifndef MODELVIEWER_VERSION
#  define MODELVIEWER_VERSION "1.0.0"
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

    QApplication app(argc, argv);

    // 应用信息（组织名/应用名由 SettingsService 统一设置，保证 QSettings 路径兼容）
    QApplication::setApplicationVersion(QStringLiteral(MODELVIEWER_VERSION));
    SettingsService::initialize();
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/app-icon.svg")));

    // 统一日志：Qt 消息 + OSG notify 落盘，便于事后排查崩溃/加载失败
    Logger::init();

    // OSG 插件与 GDAL/PROJ 数据目录：均位于可执行文件同级目录
    const QString appDir = QCoreApplication::applicationDirPath();
    qputenv("OSG_LIBRARY_PATH", appDir.toUtf8().constData());
    qputenv("GDAL_DATA", (appDir + "/gdal-data").toUtf8().constData());
    qputenv("PROJ_LIB", (appDir + "/proj-data").toUtf8().constData());

    // Initialize i18n with system language (default Chinese)
    const I18nManager::Language lang = I18nManager::systemLanguage();
    I18nManager::instance().setLanguage(lang);

    int exitCode = 0;
    {
        MainWindow window;
        window.show();

        // If a file was passed as argument, open it
        if (argc > 1)
        {
            const QString filePath = QString::fromLocal8Bit(argv[1]);
            window.loadModel(filePath);
        }

        exitCode = app.exec();
    }

    Logger::shutdown();
    return exitCode;
}
