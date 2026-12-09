#pragma once

#include <osg/ref_ptr>
#include <osg/observer_ptr>
#include <osg/Group>
#include <osg/Node>
#include <osg/Camera>
#include <osg/Texture2D>
#include <osg/Program>
#include <osg/Uniform>
#include <osg/Geode>
#include <osgViewer/Viewer>

#include <array>

// 屏幕空间后处理管理器：用一张离屏 RTT 纹理承载模型渲染结果，再通过
// 全屏 quad + 单个 GLSL 着色器叠加多种风格化滤镜。所有效果共用一个
// fragment shader，由位掩码 uEffectMask 控制启用项，因此多层滤镜可以
// 同时生效而无需额外的 FBO 往返。
class PostProcessManager
{
public:
    enum Effect
    {
        EdgeDetection = 0,
        SSAO,
        Bloom,
        Grayscale,
        Sepia,
        FilmStyle,
        CoolTone,
        WarmTone,
        HighContrast,
        Desaturate,
        Invert,
        ChromaticAberration,
        ColorSplit,
        Cyberpunk,
        InkWash,
        OilPainting,
        NightVision,
        ThermalImaging,
        FilmGrain,
        ColorCorrection,
        MotionBlur,
        HDRTonemap,
        EffectCount
    };

    PostProcessManager();

    // 建立 RTT 相机（镜像主相机视角）与后处理相机。contentToRender 会被
    // 临时挂到 RTT 相机下，detach() 时再挂回 sceneWrapper。
    void setup(osg::Group* sceneWrapper, osg::Group* contentToRender,
               osgViewer::Viewer* viewer, int w, int h);
    void detach(osg::Group* sceneWrapper);
    void resize(int w, int h);
    void updateTime(float t);

    void setEffectEnabled(Effect e, bool on);
    void setEffectParam0(Effect e, float v);
    void setEffectParam1(Effect e, float v);

    bool  isEffectEnabled(Effect e) const { return m_params[e].enabled; }
    float effectParam0(Effect e)    const { return m_params[e].param0; }
    float effectParam1(Effect e)    const { return m_params[e].param1; }

    bool isInitialized() const { return m_initialized; }
    bool hasEnabledEffects() const;

private:
    osg::ref_ptr<osg::Texture2D> createColorTexture(int w, int h);
    osg::ref_ptr<osg::Texture2D> createDepthTexture(int w, int h);
    osg::ref_ptr<osg::Geode>     createFullscreenQuad();
    void                         buildProgram();
    void                         updateEffectMaskUniform();

    struct EffectParams
    {
        bool  enabled = false;
        float param0  = 0.5f;
        float param1  = 0.5f;
    };

    osg::observer_ptr<osg::Camera> m_mainCamera;
    osg::ref_ptr<osg::Camera>      m_rttCamera;
    osg::ref_ptr<osg::Camera>      m_postCamera;
    osg::ref_ptr<osg::Texture2D>   m_colorTex;
    osg::ref_ptr<osg::Texture2D>   m_depthTex;
    osg::ref_ptr<osg::Program>     m_program;
    osg::ref_ptr<osg::Geode>       m_quad;
    osg::observer_ptr<osg::Group>  m_sceneRoot;

    osg::ref_ptr<osg::Uniform> m_uEffectMask;
    osg::ref_ptr<osg::Uniform> m_uParam0;
    osg::ref_ptr<osg::Uniform> m_uParam1;
    osg::ref_ptr<osg::Uniform> m_uResolution;
    osg::ref_ptr<osg::Uniform> m_uTime;

    std::array<EffectParams, EffectCount> m_params;
    int  m_width  = 1;
    int  m_height = 1;
    bool m_initialized = false;

    unsigned int m_savedMainCullMask = 0xffffffffu;
    unsigned int m_savedContentMask  = 0xffffffffu;
};
