#include "ui/MaterialPreviewWidget.h"

#include <QMouseEvent>
#include <QPalette>
#include <QOpenGLContext>
#include <QOpenGLFunctions_1_1>
#include <QOpenGLVersionFunctionsFactory>

#include <algorithm>
#include <cmath>

#ifndef M_PI
#  define M_PI 3.14159265358979323846
#endif

MaterialPreviewWidget::MaterialPreviewWidget(QWidget* parent)
    : QOpenGLWidget(parent)
{
    setMinimumSize(120, 120);
    setMaximumHeight(180);
    setMouseTracking(true);
}

MaterialPreviewWidget::~MaterialPreviewWidget()
{
    // 析构时 GL 上下文可能仍与控件绑定，主动释放一次避免警告
    makeCurrent();
    doneCurrent();
}

void MaterialPreviewWidget::initializeGL()
{
    m_gl = QOpenGLVersionFunctionsFactory::get<QOpenGLFunctions_1_1>(
        QOpenGLContext::currentContext());
    if (!m_gl)
        return;

    m_gl->initializeOpenGLFunctions();
    m_gl->glEnable(GL_DEPTH_TEST);
    m_gl->glEnable(GL_LIGHTING);
    m_gl->glEnable(GL_LIGHT0);
    m_gl->glEnable(GL_COLOR_MATERIAL);
    m_gl->glColorMaterial(GL_FRONT_AND_BACK, GL_AMBIENT_AND_DIFFUSE);

    const float lightPos[4]     = {0.4f, 0.6f, 1.0f, 0.0f};
    const float lightDiffuse[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    const float lightAmbient[4] = {0.28f, 0.28f, 0.30f, 1.0f};
    m_gl->glLightfv(GL_LIGHT0, GL_POSITION, lightPos);
    m_gl->glLightfv(GL_LIGHT0, GL_DIFFUSE, lightDiffuse);
    m_gl->glLightfv(GL_LIGHT0, GL_AMBIENT, lightAmbient);
}

void MaterialPreviewWidget::paintGL()
{
    if (!m_gl)
        return;

    if (m_twoSided)
        m_gl->glDisable(GL_CULL_FACE);
    else
        m_gl->glEnable(GL_CULL_FACE);

    // 底色跟随主题明暗，避免浅色主题下出现突兀的黑色方块
    const QColor base = palette().color(QPalette::Window);
    const bool isDark = (base.red() + base.green() + base.blue()) / 3 < 128;
    const float bg = isDark ? 0.16f : 0.82f;

    m_gl->glClearColor(bg, bg, bg * 1.03f, 1.0f);
    m_gl->glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    const double aspect = static_cast<double>(std::max(width(), 1)) /
                          static_cast<double>(std::max(height(), 1));
    const double fovyRad = 45.0 * M_PI / 180.0;
    const double top = 0.1 * std::tan(fovyRad * 0.5);
    const double right = top * aspect;

    m_gl->glMatrixMode(GL_PROJECTION);
    m_gl->glLoadIdentity();
    m_gl->glFrustum(-right, right, -top, top, 0.1, 100.0);

    m_gl->glMatrixMode(GL_MODELVIEW);
    m_gl->glLoadIdentity();
    m_gl->glTranslatef(0.0f, 0.0f, -3.0f);
    m_gl->glRotatef(m_rotationX, 1.0f, 0.0f, 0.0f);
    m_gl->glRotatef(m_rotationY, 0.0f, 1.0f, 0.0f);

    const float d[4] = {static_cast<float>(m_diffuseColor.redF()),
                        static_cast<float>(m_diffuseColor.greenF()),
                        static_cast<float>(m_diffuseColor.blueF()),
                        m_opacity};
    const float s[4] = {static_cast<float>(m_specularColor.redF()),
                        static_cast<float>(m_specularColor.greenF()),
                        static_cast<float>(m_specularColor.blueF()),
                        1.0f};
    const float e[4] = {static_cast<float>(m_emissiveColor.redF() * m_emissiveIntensity),
                        static_cast<float>(m_emissiveColor.greenF() * m_emissiveIntensity),
                        static_cast<float>(m_emissiveColor.blueF() * m_emissiveIntensity),
                        1.0f};
    m_gl->glMaterialfv(GL_FRONT_AND_BACK, GL_DIFFUSE, d);
    m_gl->glMaterialfv(GL_FRONT_AND_BACK, GL_SPECULAR, s);
    m_gl->glMaterialfv(GL_FRONT_AND_BACK, GL_EMISSION, e);
    m_gl->glMaterialf(GL_FRONT_AND_BACK, GL_SHININESS, std::max(1.0f, m_shininess));

    // 经纬度细分球体（20 x 30 段），法线即单位球面方向
    const int stacks = 20;
    const int slices = 30;
    m_gl->glBegin(GL_TRIANGLES);
    for (int i = 0; i < stacks; ++i)
    {
        for (int j = 0; j < slices; ++j)
        {
            const float t1 = static_cast<float>(i) * static_cast<float>(M_PI) / stacks;
            const float t2 = static_cast<float>(i + 1) * static_cast<float>(M_PI) / stacks;
            const float p1 = static_cast<float>(j) * 2.0f * static_cast<float>(M_PI) / slices;
            const float p2 = static_cast<float>(j + 1) * 2.0f * static_cast<float>(M_PI) / slices;

            const float x1 = std::sin(t1) * std::cos(p1), y1 = std::cos(t1), z1 = std::sin(t1) * std::sin(p1);
            const float x2 = std::sin(t1) * std::cos(p2), y2 = std::cos(t1), z2 = std::sin(t1) * std::sin(p2);
            const float x3 = std::sin(t2) * std::cos(p2), y3 = std::cos(t2), z3 = std::sin(t2) * std::sin(p2);
            const float x4 = std::sin(t2) * std::cos(p1), y4 = std::cos(t2), z4 = std::sin(t2) * std::sin(p1);

            m_gl->glNormal3f(x1, y1, z1); m_gl->glVertex3f(x1, y1, z1);
            m_gl->glNormal3f(x2, y2, z2); m_gl->glVertex3f(x2, y2, z2);
            m_gl->glNormal3f(x3, y3, z3); m_gl->glVertex3f(x3, y3, z3);

            m_gl->glNormal3f(x1, y1, z1); m_gl->glVertex3f(x1, y1, z1);
            m_gl->glNormal3f(x3, y3, z3); m_gl->glVertex3f(x3, y3, z3);
            m_gl->glNormal3f(x4, y4, z4); m_gl->glVertex3f(x4, y4, z4);
        }
    }
    m_gl->glEnd();
}

void MaterialPreviewWidget::resizeGL(int w, int h)
{
    if (m_gl && h > 0)
        m_gl->glViewport(0, 0, w, h);
}

void MaterialPreviewWidget::mousePressEvent(QMouseEvent* e)
{
    m_lastMousePos = e->pos();
}

void MaterialPreviewWidget::mouseMoveEvent(QMouseEvent* e)
{
    if (!(e->buttons() & Qt::LeftButton))
        return;
    const QPoint d = e->pos() - m_lastMousePos;
    m_rotationY += d.x() * 0.5f;
    m_rotationX += d.y() * 0.5f;
    m_rotationX = std::clamp(m_rotationX, -89.0f, 89.0f);
    m_lastMousePos = e->pos();
    update();
}

void MaterialPreviewWidget::setDiffuseColor(const QColor& c)
{
    m_diffuseColor = c;
    update();
}

void MaterialPreviewWidget::setEmissiveColor(const QColor& c, float intensity)
{
    m_emissiveColor = c;
    m_emissiveIntensity = intensity;
    update();
}

void MaterialPreviewWidget::setSpecularColor(const QColor& c)
{
    m_specularColor = c;
    update();
}

void MaterialPreviewWidget::setShininess(float s)
{
    m_shininess = s;
    update();
}

void MaterialPreviewWidget::setOpacity(float o)
{
    m_opacity = o;
    update();
}

void MaterialPreviewWidget::setTwoSided(bool twoSided)
{
    m_twoSided = twoSided;
    update();
}
