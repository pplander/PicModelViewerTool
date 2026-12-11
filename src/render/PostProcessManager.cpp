#include "render/PostProcessManager.h"

#include <osg/Shader>
#include <osg/Geometry>
#include <osg/StateSet>
#include <osg/StateAttribute>
#include <osg/CullSettings>
#include <osg/Matrix>
#include <osg/FrameBufferObject>

#include <algorithm>

namespace {

// 场景节点（含模型与高亮/线框叠加层）由 RTT 相机负责渲染，主相机只渲染
// RTT 相机与后处理相机这两个"虚拟节点"，避免重复绘制。
constexpr unsigned int kSceneMask     = 0x1u;
constexpr unsigned int kRttCameraMask = 0x2u;
constexpr unsigned int kPostFxMask    = 0x4u;

// 与 OSGWidget::HIGHLIGHT_NODE_MASK 保持一致：高亮框、线框叠加层挂在模型
// 根节点下，RTT 相机必须同时渲染它们，否则开启滤镜后选中框会消失。
constexpr unsigned int kHighlightMask = 0x80000000u;

} // namespace

static const char* kPostFxVertexShader = R"(
#version 330 core
layout(location = 0) in vec2 vPos;
out vec2 vTexCoord;
void main() {
    vTexCoord   = vPos;
    gl_Position = vec4(vPos * 2.0 - 1.0, 0.0, 1.0);
}
)";

static const char* kPostFxFragmentShader = R"(
#version 330 core
uniform sampler2D uColor;
uniform sampler2D uDepth;
uniform int   uEffectMask;
uniform float uParam0[22];
uniform float uParam1[22];
uniform vec2  uResolution;
uniform float uTime;
in  vec2 vTexCoord;
out vec4 fragColor;

vec3 sampleRGB(vec2 uv) { return texture(uColor, uv).rgb; }

vec3 applyEdge(vec3 col, vec2 uv) {
    vec2 t = 1.0 / uResolution;
    float gx =
        -sampleRGB(uv + vec2(-t.x,-t.y)).r - 2.0*sampleRGB(uv+vec2(-t.x,0)).r - sampleRGB(uv+vec2(-t.x,t.y)).r
        +sampleRGB(uv + vec2( t.x,-t.y)).r + 2.0*sampleRGB(uv+vec2( t.x,0)).r + sampleRGB(uv+vec2( t.x,t.y)).r;
    float gy =
        -sampleRGB(uv + vec2(-t.x,-t.y)).r - 2.0*sampleRGB(uv+vec2(0,-t.y)).r - sampleRGB(uv+vec2(t.x,-t.y)).r
        +sampleRGB(uv + vec2(-t.x, t.y)).r + 2.0*sampleRGB(uv+vec2(0, t.y)).r + sampleRGB(uv+vec2(t.x, t.y)).r;
    float edge = sqrt(gx*gx + gy*gy);
    float thresh = mix(0.05, 0.6, clamp(uParam0[0], 0.0, 1.0));
    float edgeMask = smoothstep(thresh, thresh + 0.08, edge);
    return mix(col, vec3(edgeMask), 0.85);
}

vec3 applySSAO(vec3 col, vec2 uv) {
    // Widen the sampling radius to cover geometry silhouettes and use a smooth
    // depth difference instead of a hard threshold; otherwise the perspective
    // window-depth deltas stay far below the old epsilon and AO stays invisible.
    float radius = mix(0.02, 0.12, clamp(uParam0[1], 0.0, 1.0));
    float strength = clamp(uParam1[1], 0.0, 1.0);
    float depth = texture(uDepth, uv).r;
    if (depth >= 0.9999) return col; // skip background pixels
    float occ = 0.0;
    for (int i = 0; i < 8; i++) {
        float a = float(i) * 0.7854;
        vec2 off = vec2(cos(a), sin(a)) * radius * (float(i+1)/8.0);
        float sd = texture(uDepth, uv + off).r;
        // A sample closer to the camera (smaller window depth) occludes this pixel.
        occ += smoothstep(0.0, 0.03, depth - sd);
    }
    float ao = 1.0 - clamp(occ / 8.0, 0.0, 1.0) * strength;
    return col * ao;
}

vec3 applyBloom(vec3 col, vec2 uv) {
    // Bias the threshold down and boost strength so default params show bloom.
    float threshold = clamp(uParam0[2] - 0.25, 0.05, 0.95);
    float strength  = uParam1[2] * 1.5;
    vec2 t = 1.0 / uResolution;
    vec3 bloom = vec3(0.0);
    for (int x = -2; x <= 2; x++) {
        for (int y = -2; y <= 2; y++) {
            vec3 s = sampleRGB(uv + vec2(x, y) * t * 2.0);
            float lum = dot(s, vec3(0.2126, 0.7152, 0.0722));
            bloom += s * step(threshold, lum);
        }
    }
    bloom /= 25.0;
    return col + bloom * strength;
}

vec3 applyGrayscale(vec3 col) {
    float gray = dot(col, vec3(0.2126, 0.7152, 0.0722));
    return mix(col, vec3(gray), uParam0[3]);
}

vec3 applySepia(vec3 col) {
    vec3 s = vec3(dot(col, vec3(0.393, 0.769, 0.189)),
                  dot(col, vec3(0.349, 0.686, 0.168)),
                  dot(col, vec3(0.272, 0.534, 0.131)));
    return mix(col, s, uParam0[4]);
}

vec3 applyFilmStyle(vec3 col) {
    float str = uParam0[5];
    col = pow(max(col, vec3(0.0)), vec3(mix(1.0, 1.0 / 1.2, str)));
    float g = dot(col, vec3(0.2126, 0.7152, 0.0722));
    return mix(col, vec3(g), 0.12 * str);
}

vec3 applyCoolTone(vec3 col) {
    vec3 cool = vec3(col.r * 0.85, col.g * 0.95, min(1.0, col.b * 1.15));
    return mix(col, cool, uParam0[6]);
}

vec3 applyWarmTone(vec3 col) {
    vec3 warm = vec3(min(1.0, col.r * 1.12), col.g * 0.95, col.b * 0.88);
    return mix(col, warm, uParam0[7]);
}

vec3 applyHighContrast(vec3 col) {
    float c = mix(1.0, 3.0, uParam0[8]);
    return clamp((col - 0.5) * c + 0.5, 0.0, 1.0);
}

vec3 applyDesaturate(vec3 col) {
    float g = dot(col, vec3(0.2126, 0.7152, 0.0722));
    return mix(col, vec3(g), uParam0[9]);
}

vec3 applyInvert(vec3 col) {
    return mix(col, 1.0 - col, uParam0[10]);
}

vec3 applyChromaticAberration(vec2 uv) {
    float s = uParam0[11] * 0.01;
    vec2 dir = uv - 0.5;
    float r = texture(uColor, uv + dir * s).r;
    float g = texture(uColor, uv).g;
    float b = texture(uColor, uv - dir * s).b;
    return vec3(r, g, b);
}

vec3 applyColorSplit(vec2 uv) {
    float str = uParam0[12] * 0.15;
    vec3 shifted = vec3(fract(sin(dot(uv + str, vec2(12.9898, 78.233))) * 43758.5453),
                        fract(sin(dot(uv, vec2(12.9898, 78.233))) * 43758.5453),
                        fract(sin(dot(uv - str, vec2(12.9898, 78.233))) * 43758.5453));
    vec3 base = sampleRGB(uv);
    return mix(base, base * shifted * 2.0, str * 4.0);
}

vec3 applyCyberpunk(vec3 col) {
    float g = dot(col, vec3(0.2126, 0.7152, 0.0722));
    vec3 cyber = vec3(g * 0.3 + col.b * 0.7, g * 0.1, col.r * 0.5 + col.b * 0.8);
    return mix(col, cyber, uParam0[13]);
}

vec3 applyInkWash(vec3 col, vec2 uv) {
    float g = dot(col, vec3(0.2126, 0.7152, 0.0722));
    float edge = pow(1.0 - texture(uDepth, uv).r, 3.0);
    return mix(col, vec3(g) * mix(1.0, 0.0, edge), uParam0[14]);
}

vec3 applyOilPainting(vec3 col, vec2 uv) {
    float n = floor(fract(sin(dot(uv * uResolution * mix(4.0, 20.0, uParam0[15]), vec2(12.9898, 78.233))) * 43758.5453) * 4.0) / 4.0;
    return mix(col, col * n * 1.5, uParam0[15] * 0.6);
}

vec3 applyNightVision(vec3 col, vec2 uv) {
    float g = dot(col, vec3(0.2126, 0.7152, 0.0722));
    float grain = fract(sin(dot(uv * uResolution + uTime * 100.0, vec2(12.9898, 78.233))) * 43758.5453) * 0.15;
    vec3 nv = vec3(0.0, g + grain, 0.0);
    return mix(col, nv, uParam0[16]);
}

vec3 applyThermal(vec3 col) {
    float g = dot(col, vec3(0.2126, 0.7152, 0.0722));
    vec3 thermal = mix(vec3(0.0,0.0,1.0), mix(vec3(0.0,1.0,0.0), vec3(1.0,0.0,0.0), g), g);
    return mix(col, thermal, uParam0[17]);
}

vec3 applyFilmGrain(vec3 col, vec2 uv) {
    float intensity = uParam0[18] * 0.15;
    float noise = fract(sin(dot(uv * uResolution + uTime * 100.0,
                                vec2(12.9898, 78.233))) * 43758.5453);
    return col + (noise - 0.5) * intensity;
}

vec3 applyColorCorrection(vec3 col) {
    // Let the default params (0.5) already produce a slight brightness/saturation
    // change so that enabling the effect is always visibly different.
    float brightness = mix(0.6, 1.6, uParam0[19]);
    float saturation = mix(0.3, 1.9, uParam1[19]);
    col *= brightness;
    float g = dot(col, vec3(0.2126, 0.7152, 0.0722));
    return mix(vec3(g), col, saturation);
}

vec3 applyMotionBlur(vec3 col, vec2 uv) {
    float s = uParam0[20] * 0.02;
    vec2 dir = (uv - 0.5) * s;
    vec3 result = col;
    for (int i = 1; i < 8; i++)
        result += sampleRGB(uv - dir * float(i));
    return result / 8.0;
}

vec3 applyHDR(vec3 col) {
    float exposure = uParam0[21] * 2.0;
    col *= exposure;
    col = col / (col + vec3(1.0));
    return pow(max(col, vec3(0.0)), vec3(1.0 / 2.2));
}

bool effectEnabled(int idx) {
    return (uEffectMask & (1 << idx)) != 0;
}

void main() {
    vec2 uv  = vTexCoord;
    vec3 col = sampleRGB(uv);

    if (effectEnabled(0)) col = applyEdge(col, uv);
    if (effectEnabled(1)) col = applySSAO(col, uv);
    if (effectEnabled(2)) col = applyBloom(col, uv);
    if (effectEnabled(3)) col = applyGrayscale(col);
    if (effectEnabled(4)) col = applySepia(col);
    if (effectEnabled(5)) col = applyFilmStyle(col);
    if (effectEnabled(6)) col = applyCoolTone(col);
    if (effectEnabled(7)) col = applyWarmTone(col);
    if (effectEnabled(8)) col = applyHighContrast(col);
    if (effectEnabled(9)) col = applyDesaturate(col);
    if (effectEnabled(10)) col = applyInvert(col);
    if (effectEnabled(11)) col = applyChromaticAberration(uv);
    if (effectEnabled(12)) col = applyColorSplit(uv);
    if (effectEnabled(13)) col = applyCyberpunk(col);
    if (effectEnabled(14)) col = applyInkWash(col, uv);
    if (effectEnabled(15)) col = applyOilPainting(col, uv);
    if (effectEnabled(16)) col = applyNightVision(col, uv);
    if (effectEnabled(17)) col = applyThermal(col);
    if (effectEnabled(18)) col = applyFilmGrain(col, uv);
    if (effectEnabled(19)) col = applyColorCorrection(col);
    if (effectEnabled(20)) col = applyMotionBlur(col, uv);
    if (effectEnabled(21)) col = applyHDR(col);

    fragColor = vec4(col, 1.0);
}
)";

PostProcessManager::PostProcessManager()
{
    m_params[EdgeDetection].param0 = 0.55f;
    m_params[SSAO].param0 = 0.5f;   m_params[SSAO].param1 = 0.8f;
    m_params[Bloom].param0 = 0.7f;  m_params[Bloom].param1 = 0.5f;
    m_params[Grayscale].param0 = 1.0f;
    m_params[Sepia].param0 = 0.8f;
    m_params[FilmStyle].param0 = 0.7f;
    m_params[CoolTone].param0 = 0.5f;
    m_params[WarmTone].param0 = 0.5f;
    m_params[HighContrast].param0 = 0.5f;
    m_params[Desaturate].param0 = 0.5f;
    m_params[Invert].param0 = 1.0f;
    m_params[ChromaticAberration].param0 = 0.5f;
    m_params[ColorSplit].param0 = 0.3f;
    m_params[Cyberpunk].param0 = 0.7f;
    m_params[InkWash].param0 = 0.7f;
    m_params[OilPainting].param0 = 0.6f;
    m_params[NightVision].param0 = 0.8f;
    m_params[ThermalImaging].param0 = 0.8f;
    m_params[FilmGrain].param0 = 0.3f;
    m_params[ColorCorrection].param0 = 0.5f; m_params[ColorCorrection].param1 = 0.5f;
    m_params[MotionBlur].param0 = 0.5f;
    m_params[HDRTonemap].param0 = 0.5f;
}

osg::ref_ptr<osg::Texture2D> PostProcessManager::createColorTexture(int w, int h)
{
    auto* tex = new osg::Texture2D;
    tex->setTextureSize(w, h);
    tex->setInternalFormat(GL_RGBA8);
    tex->setSourceFormat(GL_RGBA);
    tex->setSourceType(GL_UNSIGNED_BYTE);
    tex->setFilter(osg::Texture2D::MIN_FILTER, osg::Texture2D::LINEAR);
    tex->setFilter(osg::Texture2D::MAG_FILTER, osg::Texture2D::LINEAR);
    tex->setWrap(osg::Texture2D::WRAP_S, osg::Texture2D::CLAMP_TO_EDGE);
    tex->setWrap(osg::Texture2D::WRAP_T, osg::Texture2D::CLAMP_TO_EDGE);
    tex->setResizeNonPowerOfTwoHint(false);
    return tex;
}

osg::ref_ptr<osg::Texture2D> PostProcessManager::createDepthTexture(int w, int h)
{
    auto* tex = new osg::Texture2D;
    tex->setTextureSize(w, h);
    tex->setInternalFormat(GL_DEPTH_COMPONENT24);
    tex->setSourceFormat(GL_DEPTH_COMPONENT);
    tex->setSourceType(GL_UNSIGNED_INT);
    tex->setFilter(osg::Texture2D::MIN_FILTER, osg::Texture2D::NEAREST);
    tex->setFilter(osg::Texture2D::MAG_FILTER, osg::Texture2D::NEAREST);
    tex->setWrap(osg::Texture2D::WRAP_S, osg::Texture2D::CLAMP_TO_EDGE);
    tex->setWrap(osg::Texture2D::WRAP_T, osg::Texture2D::CLAMP_TO_EDGE);
    tex->setResizeNonPowerOfTwoHint(false);
    return tex;
}

osg::ref_ptr<osg::Geode> PostProcessManager::createFullscreenQuad()
{
    auto* geom = new osg::Geometry;
    auto* verts = new osg::Vec2Array(4);
    (*verts)[0].set(0.0f, 0.0f);
    (*verts)[1].set(1.0f, 0.0f);
    (*verts)[2].set(0.0f, 1.0f);
    (*verts)[3].set(1.0f, 1.0f);
    geom->setVertexArray(verts);
    geom->addPrimitiveSet(new osg::DrawArrays(GL_TRIANGLE_STRIP, 0, 4));
    geom->setUseDisplayList(false);
    geom->setUseVertexBufferObjects(true);
    geom->setDataVariance(osg::Object::STATIC);

    auto* geode = new osg::Geode;
    geode->addDrawable(geom);
    geode->setCullingActive(false);
    return geode;
}

void PostProcessManager::buildProgram()
{
    m_program = new osg::Program;
    m_program->addShader(new osg::Shader(osg::Shader::VERTEX, kPostFxVertexShader));
    m_program->addShader(new osg::Shader(osg::Shader::FRAGMENT, kPostFxFragmentShader));
    m_program->addBindAttribLocation("vPos", 0);
}

bool PostProcessManager::hasEnabledEffects() const
{
    for (const auto& p : m_params)
    {
        if (p.enabled)
            return true;
    }
    return false;
}

void PostProcessManager::updateEffectMaskUniform()
{
    if (!m_uEffectMask)
        return;

    int mask = 0;
    for (int i = 0; i < EffectCount; ++i)
    {
        if (m_params[i].enabled)
            mask |= (1 << i);
    }
    m_uEffectMask->set(mask);
}

void PostProcessManager::setup(osg::Group* sceneWrapper, osg::Group* contentToRender,
                               osgViewer::Viewer* viewer, int w, int h)
{
    w = std::max(1, w);
    h = std::max(1, h);
    m_width = w;
    m_height = h;
    m_sceneRoot = sceneWrapper;

    if (!sceneWrapper || !contentToRender || !viewer)
        return;
    if (m_initialized)
        detach(sceneWrapper);

    m_mainCamera = viewer->getCamera();
    if (!m_mainCamera)
        return;

    m_savedMainCullMask = m_mainCamera->getCullMask();
    m_savedContentMask  = contentToRender->getNodeMask();

    m_colorTex = createColorTexture(w, h);
    m_depthTex = createDepthTexture(w, h);

    // ---- RTT 相机：镜像主相机视角，把模型渲染进离屏纹理 ----
    m_rttCamera = new osg::Camera;
    m_rttCamera->setReferenceFrame(osg::Transform::ABSOLUTE_RF);
    m_rttCamera->setName("PostProcessRTT");
    m_rttCamera->setRenderOrder(osg::Camera::PRE_RENDER, -1000);
    m_rttCamera->setRenderTargetImplementation(osg::Camera::FRAME_BUFFER_OBJECT);
    m_rttCamera->setViewport(0, 0, w, h);
    m_rttCamera->setClearMask(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    m_rttCamera->setClearColor(m_mainCamera->getClearColor());
    m_rttCamera->setAllowEventFocus(false);
    m_rttCamera->setComputeNearFarMode(osg::CullSettings::DO_NOT_COMPUTE_NEAR_FAR);
    m_rttCamera->setViewMatrix(m_mainCamera->getViewMatrix());
    m_rttCamera->setProjectionMatrix(m_mainCamera->getProjectionMatrix());
    m_rttCamera->attach(osg::Camera::COLOR_BUFFER0, m_colorTex.get());
    m_rttCamera->attach(osg::Camera::DEPTH_BUFFER, m_depthTex.get());
    m_rttCamera->setNodeMask(kRttCameraMask);
    // 同时接受模型内容与高亮/线框叠加层
    m_rttCamera->setCullMask(kSceneMask | kHighlightMask);
    m_rttCamera->addChild(contentToRender);

    // ---- 后处理相机：全屏 quad + 滤镜 shader ----
    m_quad = createFullscreenQuad();
    buildProgram();

    m_postCamera = new osg::Camera;
    m_postCamera->setReferenceFrame(osg::Transform::ABSOLUTE_RF);
    m_postCamera->setName("PostProcessOverlay");
    m_postCamera->setRenderOrder(osg::Camera::POST_RENDER, 1000);
    m_postCamera->setRenderTargetImplementation(osg::Camera::FRAME_BUFFER);
    // 渲染目标是 QOpenGLWidget 管理的 FBO，GL_BACK 无效，必须指定颜色附件 0，
    // 否则全屏 quad 的绘制被丢弃并产生 GL 错误。
    m_postCamera->setDrawBuffer(GL_COLOR_ATTACHMENT0_EXT);
    m_postCamera->setViewMatrix(osg::Matrix::identity());
    m_postCamera->setProjectionMatrixAsOrtho2D(0.0, 1.0, 0.0, 1.0);
    m_postCamera->setViewport(0, 0, w, h);
    m_postCamera->setClearMask(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    m_postCamera->setClearDepth(1.0);
    m_postCamera->setAllowEventFocus(false);
    m_postCamera->setComputeNearFarMode(osg::CullSettings::DO_NOT_COMPUTE_NEAR_FAR);
    m_postCamera->setNodeMask(kPostFxMask);
    m_postCamera->setCullingActive(false);
    m_postCamera->addChild(m_quad.get());

    m_uEffectMask = new osg::Uniform(osg::Uniform::INT, "uEffectMask");
    m_uEffectMask->set(0);
    m_uParam0     = new osg::Uniform(osg::Uniform::FLOAT, "uParam0", EffectCount);
    m_uParam1     = new osg::Uniform(osg::Uniform::FLOAT, "uParam1", EffectCount);
    m_uResolution = new osg::Uniform("uResolution", osg::Vec2(float(w), float(h)));
    m_uTime       = new osg::Uniform("uTime", 0.0f);

    for (int i = 0; i < EffectCount; ++i)
    {
        m_uParam0->setElement(i, m_params[i].param0);
        m_uParam1->setElement(i, m_params[i].param1);
    }
    updateEffectMaskUniform();

    osg::StateSet* ss = m_quad->getOrCreateStateSet();
    ss->setTextureAttributeAndModes(0, m_colorTex.get(), osg::StateAttribute::ON);
    ss->setTextureAttributeAndModes(1, m_depthTex.get(), osg::StateAttribute::ON);
    ss->addUniform(new osg::Uniform("uColor", 0));
    ss->addUniform(new osg::Uniform("uDepth", 1));
    ss->addUniform(m_uEffectMask.get());
    ss->addUniform(m_uParam0.get());
    ss->addUniform(m_uParam1.get());
    ss->addUniform(m_uResolution.get());
    ss->addUniform(m_uTime.get());
    ss->setAttributeAndModes(m_program.get(),
                             osg::StateAttribute::ON | osg::StateAttribute::OVERRIDE);
    ss->setMode(GL_DEPTH_TEST, osg::StateAttribute::OFF | osg::StateAttribute::OVERRIDE);
    ss->setMode(GL_BLEND,      osg::StateAttribute::OFF | osg::StateAttribute::OVERRIDE);
    ss->setMode(GL_LIGHTING,   osg::StateAttribute::OFF | osg::StateAttribute::OVERRIDE);

    sceneWrapper->addChild(m_rttCamera.get());
    sceneWrapper->addChild(m_postCamera.get());

    m_mainCamera->setCullMask(kRttCameraMask | kPostFxMask);
    contentToRender->setNodeMask(kSceneMask);
    m_initialized = true;
}

void PostProcessManager::detach(osg::Group* sceneWrapper)
{
    // RTT 建链时把内容节点改挂到了 RTT 相机下，这里先摘出来并挂回场景包装层
    if (m_rttCamera)
    {
        osg::ref_ptr<osg::Node> content;
        for (unsigned i = 0; i < m_rttCamera->getNumChildren(); ++i)
        {
            osg::Node* child = m_rttCamera->getChild(i);
            if (child && child != m_quad.get())
            {
                content = child;
                break;
            }
        }
        if (content.valid())
        {
            m_rttCamera->removeChild(content.get());
            if (sceneWrapper)
            {
                content->setNodeMask(m_savedContentMask);
                sceneWrapper->addChild(content.get());
            }
        }
    }

    if (sceneWrapper)
    {
        if (m_rttCamera)  sceneWrapper->removeChild(m_rttCamera.get());
        if (m_postCamera) sceneWrapper->removeChild(m_postCamera.get());
    }

    if (m_mainCamera.valid())
        m_mainCamera->setCullMask(m_savedMainCullMask);

    m_rttCamera   = nullptr;
    m_postCamera  = nullptr;
    m_quad        = nullptr;
    m_program     = nullptr;
    m_colorTex    = nullptr;
    m_depthTex    = nullptr;
    m_uEffectMask = nullptr;
    m_uParam0     = nullptr;
    m_uParam1     = nullptr;
    m_uResolution = nullptr;
    m_uTime       = nullptr;
    m_mainCamera   = nullptr;
    m_initialized  = false;
}

void PostProcessManager::resize(int w, int h)
{
    w = std::max(1, w);
    h = std::max(1, h);
    m_width = w;
    m_height = h;
    if (!m_initialized || !m_colorTex || !m_depthTex || !m_rttCamera || !m_postCamera)
        return;

    m_colorTex->setTextureSize(w, h);
    m_colorTex->dirtyTextureObject();
    m_colorTex->dirtyTextureParameters();
    m_depthTex->setTextureSize(w, h);
    m_depthTex->dirtyTextureObject();
    m_depthTex->dirtyTextureParameters();

    m_rttCamera->attach(osg::Camera::COLOR_BUFFER0, m_colorTex.get());
    m_rttCamera->attach(osg::Camera::DEPTH_BUFFER, m_depthTex.get());
    m_rttCamera->setViewport(0, 0, w, h);
    m_postCamera->setViewport(0, 0, w, h);
    if (m_uResolution)
        m_uResolution->set(osg::Vec2(float(w), float(h)));
}

void PostProcessManager::updateTime(float t)
{
    if (m_uTime)
        m_uTime->set(t);

    if (m_rttCamera.valid() && m_mainCamera.valid())
    {
        m_rttCamera->setViewMatrix(m_mainCamera->getViewMatrix());
        m_rttCamera->setProjectionMatrix(m_mainCamera->getProjectionMatrix());
        m_rttCamera->setClearColor(m_mainCamera->getClearColor());
        if (m_mainCamera->getViewport())
        {
            const osg::Viewport* vp = m_mainCamera->getViewport();
            m_rttCamera->setViewport(vp->x(), vp->y(), vp->width(), vp->height());
        }
    }
}

void PostProcessManager::setEffectEnabled(Effect e, bool on)
{
    m_params[e].enabled = on;
    updateEffectMaskUniform();
}

void PostProcessManager::setEffectParam0(Effect e, float v)
{
    m_params[e].param0 = v;
    if (m_uParam0)
        m_uParam0->setElement(static_cast<int>(e), v);
}

void PostProcessManager::setEffectParam1(Effect e, float v)
{
    m_params[e].param1 = v;
    if (m_uParam1)
        m_uParam1->setElement(static_cast<int>(e), v);
}
