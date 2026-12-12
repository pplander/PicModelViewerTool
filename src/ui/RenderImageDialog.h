#pragma once

#include <QDialog>
#include <QString>

class QComboBox;
class QLineEdit;
class QSpinBox;

// 出图对话框：像素尺寸 + 背景 + 抗锯齿倍数 + 输出路径。
// 真正的渲染由 OSGWidget::renderToImage() 完成，本类只收集参数。
class RenderImageDialog : public QDialog
{
    Q_OBJECT

public:
    enum BackgroundMode
    {
        WhiteBackground = 0,
        TransparentBackground,
        CurrentBackground
    };

    explicit RenderImageDialog(QWidget* parent = nullptr);

    int imageWidth() const { return m_width; }
    int imageHeight() const { return m_height; }
    BackgroundMode backgroundMode() const { return static_cast<BackgroundMode>(m_backgroundMode); }
    // 超采样倍数：先按 width*N 渲染再平滑缩放，边缘更干净
    int supersampleFactor() const;
    QString filePath() const { return m_path; }
    void setFilePath(const QString& path);

protected:
    void changeEvent(QEvent* event) override;

private:
    void buildUi();
    void browseForPath();

    // 重建 UI 时用来恢复上次的输入
    int     m_width = 1920;
    int     m_height = 1080;
    int     m_backgroundMode = WhiteBackground;
    int     m_sampleIndex = 1;      // 0=1x, 1=2x, 2=3x
    QString m_path;

    QSpinBox*  m_widthSpin = nullptr;
    QSpinBox*  m_heightSpin = nullptr;
    QComboBox* m_presetCombo = nullptr;
    QComboBox* m_backgroundCombo = nullptr;
    QComboBox* m_sampleCombo = nullptr;
    QLineEdit* m_pathEdit = nullptr;
};
