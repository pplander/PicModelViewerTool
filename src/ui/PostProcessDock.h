#pragma once

#include <QDockWidget>
#include <array>

#include "render/PostProcessManager.h"

class QCheckBox;
class QSlider;
class QLabel;
class QVBoxLayout;
class OSGWidget;

// 后处理滤镜面板：每个效果一行开关 + 1~2 个参数滑杆。
class PostProcessDock : public QDockWidget
{
    Q_OBJECT

public:
    explicit PostProcessDock(PostProcessManager* mgr, OSGWidget* osgWidget,
                             QWidget* parent = nullptr);

protected:
    void changeEvent(QEvent* event) override;

private:
    struct EffectRow
    {
        QCheckBox* check   = nullptr;
        QSlider*   slider0 = nullptr;
        QLabel*    label0  = nullptr;
        QSlider*   slider1 = nullptr;
        QLabel*    label1  = nullptr;
    };

    void buildUi();
    void addEffectRow(QVBoxLayout* layout,
                      PostProcessManager::Effect e,
                      const QString& name,
                      const QString& p0Label, float p0def,
                      const QString& p1Label = {}, float p1def = 0.5f);

    PostProcessManager* m_mgr = nullptr;
    OSGWidget*          m_osgWidget = nullptr;
    std::array<EffectRow, PostProcessManager::EffectCount> m_rows{};
    bool m_initialized = false;
};
