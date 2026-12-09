#pragma once

#include <QOpenGLWidget>
#include <QColor>
#include <QPoint>

class QOpenGLFunctions_1_1;

// 材质预览球：固定管线绘制一个受光照的球体，实时反映当前材质的
// 漫反射/高光/自发光/透明/双面等属性，避免"盲改材质"。
class MaterialPreviewWidget : public QOpenGLWidget
{
    Q_OBJECT

public:
    explicit MaterialPreviewWidget(QWidget* parent = nullptr);
    ~MaterialPreviewWidget() override;

    void setDiffuseColor(const QColor& color);
    void setEmissiveColor(const QColor& color, float intensity);
    void setSpecularColor(const QColor& color);
    void setShininess(float shininess);
    void setOpacity(float opacity);
    void setTwoSided(bool twoSided);

protected:
    void initializeGL() override;
    void paintGL() override;
    void resizeGL(int w, int h) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;

private:
    QOpenGLFunctions_1_1* m_gl = nullptr;

    QColor m_diffuseColor  = Qt::white;
    QColor m_emissiveColor = Qt::black;
    float  m_emissiveIntensity = 0.0f;
    QColor m_specularColor = Qt::gray;
    float  m_shininess = 32.0f;
    float  m_opacity   = 1.0f;
    bool   m_twoSided  = false;

    // 拖动旋转
    float  m_rotationX = 20.0f;
    float  m_rotationY = -30.0f;
    QPoint m_lastMousePos;
};
