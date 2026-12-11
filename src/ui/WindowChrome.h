#pragma once

#include "core/SettingsService.h"

#include <QEvent>
#include <QObject>
#include <QWidget>

#ifdef Q_OS_WIN
#  include <windows.h>
#endif

// 窗口系统装饰（标题栏）的主题适配：主窗口与所有对话框共用，
// 避免深色主题下弹出白色标题栏的割裂感。
namespace WindowChrome {

// 让系统标题栏跟随深/浅色主题（DWMWA_USE_IMMERSIVE_DARK_MODE）。
// 运行时加载 dwmapi，避免新增链接依赖，在旧系统上安全失败。
inline void applyDarkTitleBar(QWidget* widget, bool dark)
{
#ifdef Q_OS_WIN
    using DwmSetWindowAttributeFn = HRESULT(WINAPI*)(HWND, DWORD, LPCVOID, DWORD);
    static DwmSetWindowAttributeFn setAttribute = []() -> DwmSetWindowAttributeFn {
        HMODULE dwmapi = ::LoadLibraryW(L"dwmapi.dll");
        if (!dwmapi)
            return nullptr;
        return reinterpret_cast<DwmSetWindowAttributeFn>(
            ::GetProcAddress(dwmapi, "DwmSetWindowAttribute"));
    }();
    if (!setAttribute || !widget)
        return;

    const HWND hwnd = reinterpret_cast<HWND>(widget->winId());
    BOOL value = dark ? TRUE : FALSE;
    // 20 = DWMWA_USE_IMMERSIVE_DARK_MODE（Win10 20H1+），19 为早期版本编号
    if (FAILED(setAttribute(hwnd, 20, &value, sizeof(value))))
        setAttribute(hwnd, 19, &value, sizeof(value));
#else
    Q_UNUSED(widget);
    Q_UNUSED(dark);
#endif
}

// 安装到 QApplication 上：每个顶层窗口显示时按当前主题刷新标题栏，
// 这样对话框、消息框等临时窗口不必各自持有 DWM 调用。
// 主题序号 1 = Light，其余（Dark / Nord / Solarized）都是深色。
class TitleBarThemeFilter : public QObject
{
public:
    explicit TitleBarThemeFilter(QObject* parent = nullptr) : QObject(parent) {}

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::Show)
        {
            if (auto* widget = qobject_cast<QWidget*>(watched))
            {
                if (widget->isWindow())
                    applyDarkTitleBar(widget, SettingsService::theme() != 1);
            }
        }
        return QObject::eventFilter(watched, event);
    }
};

} // namespace WindowChrome
