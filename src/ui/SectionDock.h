#pragma once

#include <QDockWidget>

class QCheckBox;
class QComboBox;
class QSlider;
class QLabel;
class OSGWidget;

// 剖切面板：开关 + 轴向 + 沿轴相对位置 + 反向，实际平面由 OSGWidget 下发。
class SectionDock : public QDockWidget
{
    Q_OBJECT

public:
    explicit SectionDock(OSGWidget* osgWidget, QWidget* parent = nullptr);

protected:
    void changeEvent(QEvent* event) override;

private:
    void buildUi();
    void updateValueLabel();

    OSGWidget*  m_osgWidget    = nullptr;
    QCheckBox*  m_enableCheck  = nullptr;
    QComboBox*  m_axisCombo    = nullptr;
    QCheckBox*  m_flipCheck    = nullptr;
    QSlider*    m_offsetSlider = nullptr;
    QLabel*     m_valueLabel   = nullptr;
};
