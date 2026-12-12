#include "ui/editor/TexturePage.h"
#include "ui/editor/NodeEditorContext.h"
#include "render/OSGWidget.h"
#include "commands/EditCommand.h"

#include <QCoreApplication>

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGroupBox>
#include <QFormLayout>
#include <QFileDialog>
#include <QMessageBox>
#include <QColorDialog>
#include <QPixmap>
#include <QImage>
#include <QGridLayout>
#include <QTemporaryDir>
#include <QScrollArea>
#include <QSpacerItem>
#include <QHash>

#include <osg/MatrixTransform>
#include <osg/PositionAttitudeTransform>
#include <osg/Geode>
#include <osg/Geometry>
#include <osg/TexEnv>
#include <osg/TexMat>
#include <osg/BoundingBox>
#include <functional>
#include <osgDB/ReadFile>
#include <osgDB/FileUtils>
#include <osg/PolygonMode>
#include <osg/PolygonOffset>
#include <osg/BlendFunc>
#include <osg/CullFace>
#include <osg/Point>
#include <osg/Depth>
#include <osg/ShadeModel>
#include <osg/LineWidth>
#include <osg/PolygonOffset>
#include <osgUtil/Simplifier>
#include <osgUtil/SmoothingVisitor>
#include <osg/NodeVisitor>
#include <osg/PrimitiveSet>
#include <cmath>
#include <map>
#include <tuple>

// Texture 页：贴图选择与 UV 缩放/偏移编辑。

// ============================================================================
// Texture Page
// ============================================================================

TexturePage::TexturePage(NodeEditorContext* ctx, QWidget* parent)
    : QWidget(parent)
    , m_ctx(ctx)
{
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    m_textureScroll = new QScrollArea;
    m_textureScroll->setWidgetResizable(true);
    m_textureScroll->setFrameShape(QFrame::NoFrame);
    QWidget* content = new QWidget;
    QFormLayout* form = new QFormLayout(content);
    form->setContentsMargins(4, 4, 4, 4);

    m_textureEnabled = new QCheckBox(QCoreApplication::translate("NodeEditorDock", "Enable Texture"));
    m_textureEnabled->setObjectName(QStringLiteral("chkTextureEnabled"));
    form->addRow(m_textureEnabled);

    // Texture file path
    auto pathLayout = new QHBoxLayout;
    m_texturePathEdit = new QLineEdit;
    m_texturePathEdit->setReadOnly(true);
    m_textureBrowseBtn = new QPushButton(QCoreApplication::translate("NodeEditorDock", "Browse..."));
    pathLayout->addWidget(m_texturePathEdit, 1);
    pathLayout->addWidget(m_textureBrowseBtn);
    form->addRow(QCoreApplication::translate("NodeEditorDock", "Texture File"), pathLayout);

    // Preview
    m_texturePreview = new QLabel;
    m_texturePreview->setFixedSize(128, 128);
    m_texturePreview->setAlignment(Qt::AlignCenter);
    m_texturePreview->setFrameShape(QFrame::StyledPanel);
    m_texturePreview->setText(QCoreApplication::translate("NodeEditorDock", "No Texture"));
    form->addRow(QCoreApplication::translate("NodeEditorDock", "Preview"), m_texturePreview);

    // Wrap mode
    m_wrapSCombo = new QComboBox;
    m_wrapSCombo->setObjectName(QStringLiteral("comboWrapS"));
    m_wrapSCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Repeat"), GL_REPEAT);
    m_wrapSCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Clamp to Edge"), GL_CLAMP_TO_EDGE);
    m_wrapSCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Mirror Repeat"), GL_MIRRORED_REPEAT);
    form->addRow(QCoreApplication::translate("NodeEditorDock", "Wrap S"), m_wrapSCombo);

    m_wrapTCombo = new QComboBox;
    m_wrapTCombo->setObjectName(QStringLiteral("comboWrapT"));
    m_wrapTCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Repeat"), GL_REPEAT);
    m_wrapTCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Clamp to Edge"), GL_CLAMP_TO_EDGE);
    m_wrapTCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Mirror Repeat"), GL_MIRRORED_REPEAT);
    form->addRow(QCoreApplication::translate("NodeEditorDock", "Wrap T"), m_wrapTCombo);

    // Filter mode
    m_filterCombo = new QComboBox;
    m_filterCombo->setObjectName(QStringLiteral("comboFilter"));
    m_filterCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Nearest"), 0);
    m_filterCombo->addItem(QCoreApplication::translate("NodeEditorDock", "Linear"), 1);
    m_filterCombo->addItem(QCoreApplication::translate("NodeEditorDock", "MipMap (Trilinear)"), 2);
    form->addRow(QCoreApplication::translate("NodeEditorDock", "Filter"), m_filterCombo);

    // UV scale (texture matrix). Values >1 tile the texture more (with REPEAT
    // wrap), values <1 stretch it. Effectively edits a TexMat on unit 0.
    auto* uvRow = new QHBoxLayout;
    m_textureScaleU = new QDoubleSpinBox;
    m_textureScaleU->setObjectName(QStringLiteral("spinTextureScaleU"));
    m_textureScaleU->setRange(0.01, 100.0);
    m_textureScaleU->setDecimals(3);
    m_textureScaleU->setSingleStep(0.1);
    m_textureScaleU->setValue(1.0);
    m_textureScaleU->setPrefix(QCoreApplication::translate("NodeEditorDock", "U: "));
    m_textureScaleV = new QDoubleSpinBox;
    m_textureScaleV->setObjectName(QStringLiteral("spinTextureScaleV"));
    m_textureScaleV->setRange(0.01, 100.0);
    m_textureScaleV->setDecimals(3);
    m_textureScaleV->setSingleStep(0.1);
    m_textureScaleV->setValue(1.0);
    m_textureScaleV->setPrefix(QCoreApplication::translate("NodeEditorDock", "V: "));
    uvRow->addWidget(m_textureScaleU);
    uvRow->addWidget(m_textureScaleV);
    form->addRow(QCoreApplication::translate("NodeEditorDock", "UV Scale"), uvRow);

    // UV offset: 在缩放后的 UV 上叠加平移，适合对齐瓷砖/贴花。
    auto* uvOffsetRow = new QHBoxLayout;
    m_textureOffsetU = new QDoubleSpinBox;
    m_textureOffsetU->setObjectName(QStringLiteral("spinTextureOffsetU"));
    m_textureOffsetU->setRange(-10.0, 10.0);
    m_textureOffsetU->setDecimals(3);
    m_textureOffsetU->setSingleStep(0.05);
    m_textureOffsetU->setValue(0.0);
    m_textureOffsetU->setPrefix(QCoreApplication::translate("NodeEditorDock", "U+: "));
    m_textureOffsetV = new QDoubleSpinBox;
    m_textureOffsetV->setObjectName(QStringLiteral("spinTextureOffsetV"));
    m_textureOffsetV->setRange(-10.0, 10.0);
    m_textureOffsetV->setDecimals(3);
    m_textureOffsetV->setSingleStep(0.05);
    m_textureOffsetV->setValue(0.0);
    m_textureOffsetV->setPrefix(QCoreApplication::translate("NodeEditorDock", "V+: "));
    uvOffsetRow->addWidget(m_textureOffsetU);
    uvOffsetRow->addWidget(m_textureOffsetV);
    form->addRow(QCoreApplication::translate("NodeEditorDock", "UV Offset"), uvOffsetRow);

    // Inline hint shown directly under the UV scale row, used to surface
    // status (e.g. "model has no UV coordinates") without modal dialogs.
    m_uvScaleHint = new QLabel;
    m_uvScaleHint->setWordWrap(true);
    m_uvScaleHint->setObjectName(QStringLiteral("hintText"));
    m_uvScaleHint->setText(QString());
    m_uvScaleHint->hide();
    form->addRow(QString(), m_uvScaleHint);

    m_removeTextureBtn = new QPushButton(QCoreApplication::translate("NodeEditorDock", "Remove Texture"));
    m_removeTextureBtn->setObjectName(QStringLiteral("btnRemoveTexture"));
    form->addRow(m_removeTextureBtn);

    form->addItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));

    m_textureScroll->setWidget(content);
    layout->addWidget(m_textureScroll);

    // Connections
    connect(m_textureEnabled, &QCheckBox::toggled, this, [this](bool checked) {
        if (m_updatingTexture || !m_ctx->hasTarget()) return;
        if (!checked)
        {
            // 取消勾选 = 移除贴图（可撤销），与 Remove Texture 按钮行为一致
            osg::Node* node = m_ctx->effectiveNode();
            if (!node) return;
            osg::StateSet* ss = node->getOrCreateStateSet();
            osg::Texture2D* oldTex = dynamic_cast<osg::Texture2D*>(ss->getTextureAttribute(0, osg::StateAttribute::TEXTURE));
            if (oldTex)
                m_ctx->undo->push(new TextureCommand(node, oldTex, nullptr));
        }
        updateTextureUI();
    });
    connect(m_textureBrowseBtn, &QPushButton::clicked, this, &TexturePage::browseTexture);
    connect(m_removeTextureBtn, &QPushButton::clicked, this, &TexturePage::removeTexture);
    connect(m_wrapSCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        if (!m_updatingTexture && m_ctx->hasTarget()) applyTextureWrapFilter();
    });
    connect(m_wrapTCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        if (!m_updatingTexture && m_ctx->hasTarget()) applyTextureWrapFilter();
    });
    connect(m_filterCombo, QOverload<int>::of(&QComboBox::activated), this, [this]() {
        if (!m_updatingTexture && m_ctx->hasTarget()) applyTextureWrapFilter();
    });
    // UV 缩放/偏移：editingFinished 触发（回车/失焦），避免箭头连点产生
    // 大量中间态修改；每次提交生成一条可撤销命令
    connect(m_textureScaleU, &QDoubleSpinBox::editingFinished, this, [this]() {
        if (!m_updatingTexture && m_ctx->effectiveNode()) applyTextureScale();
    });
    connect(m_textureScaleV, &QDoubleSpinBox::editingFinished, this, [this]() {
        if (!m_updatingTexture && m_ctx->effectiveNode()) applyTextureScale();
    });
    connect(m_textureOffsetU, &QDoubleSpinBox::editingFinished, this, [this]() {
        if (!m_updatingTexture && m_ctx->effectiveNode()) applyTextureScale();
    });
    connect(m_textureOffsetV, &QDoubleSpinBox::editingFinished, this, [this]() {
        if (!m_updatingTexture && m_ctx->effectiveNode()) applyTextureScale();
    });
}

void TexturePage::applyTextureWrapFilter()
{
    osg::Node* node = m_ctx->effectiveNode();
    if (!node) return;

    osg::StateSet* ss = node->getOrCreateStateSet();
    osg::Texture2D* tex = dynamic_cast<osg::Texture2D*>(ss->getTextureAttribute(0, osg::StateAttribute::TEXTURE));
    if (!tex) return;

    // Save old values
    osg::Texture::WrapMode oldWrapS = tex->getWrap(osg::Texture::WRAP_S);
    osg::Texture::WrapMode oldWrapT = tex->getWrap(osg::Texture::WRAP_T);
    osg::Texture::FilterMode oldMinF = tex->getFilter(osg::Texture::MIN_FILTER);
    osg::Texture::FilterMode oldMagF = tex->getFilter(osg::Texture::MAG_FILTER);

    // Compute new values
    osg::Texture::WrapMode newWrapS = static_cast<osg::Texture::WrapMode>(m_wrapSCombo->currentData().toInt());
    osg::Texture::WrapMode newWrapT = static_cast<osg::Texture::WrapMode>(m_wrapTCombo->currentData().toInt());

    int filterIdx = m_filterCombo->currentData().toInt();
    osg::Texture::FilterMode newMinF, newMagF;
    if (filterIdx == 0) { newMinF = osg::Texture::NEAREST; newMagF = osg::Texture::NEAREST; }
    else if (filterIdx == 1) { newMinF = osg::Texture::LINEAR; newMagF = osg::Texture::LINEAR; }
    else { newMinF = osg::Texture::LINEAR_MIPMAP_LINEAR; newMagF = osg::Texture::LINEAR; }

    m_ctx->undo->push(new TextureWrapFilterCommand(tex,
        oldWrapS, oldWrapT, oldMinF, oldMagF,
        newWrapS, newWrapT, newMinF, newMagF));
}

void TexturePage::applyTextureScale()
{
    osg::Node* node = m_ctx->effectiveNode();
    if (!node) return;

    const double su = m_textureScaleU->value();
    const double sv = m_textureScaleV->value();
    const double ou = m_textureOffsetU->value();
    const double ov = m_textureOffsetV->value();
    const bool isIdentity = std::abs(su - 1.0) < 1e-6 && std::abs(sv - 1.0) < 1e-6 &&
                            std::abs(ou) < 1e-6 && std::abs(ov) < 1e-6;

    // no-op 抑制：值与上次成功提交一致时不重复生成撤销条目
    // （undo/redo 后缓存会被重置，重新提交相同值仍能生效）
    if (m_uvAppliedValid &&
        std::abs(su - m_uvAppliedSU) < 1e-6 && std::abs(sv - m_uvAppliedSV) < 1e-6 &&
        std::abs(ou - m_uvAppliedOU) < 1e-6 && std::abs(ov - m_uvAppliedOV) < 1e-6)
    {
        return;
    }

    // Walk every Geometry under the target subtree, scaling its unit-0
    // TexCoord array directly. A pristine copy of the original UVs is cached
    // on the geometry's UserDataContainer (named "__OrigTexCoord0") so the
    // user can rescale to any factor without drift, and so 1.0 perfectly
    // restores the source UVs. Editing the array works for both the fixed-
    // function pipeline and any shader-driven path that samples TEXCOORD0.
    struct UVScaleVisitor : public osg::NodeVisitor
    {
        double su = 1.0, sv = 1.0;
        double ou = 0.0, ov = 0.0;
        bool identity = false;
        int touched = 0;
        int geomSeen = 0;
        int withTC = 0;
        int unsupportedTC = 0;
        int generatedPlanar = 0;
        // 每个被修改的 Geometry 一对 before/after 数组快照，供撤销/重做使用
        std::vector<UVTransformCommand::GeometryUVSnapshot> snapshots;
        UVScaleVisitor() : NodeVisitor(NodeVisitor::TRAVERSE_ALL_CHILDREN)
        {
            // Walk regardless of NodeMask so hidden subtrees are still edited.
            setNodeMaskOverride(0xFFFFFFFF);
        }

        static osg::Vec2Array* findBase(osg::Geometry* geom)
        {
            auto* udc = geom->getUserDataContainer();
            if (!udc) return nullptr;
            for (unsigned j = 0; j < udc->getNumUserObjects(); ++j)
            {
                osg::Object* o = udc->getUserObject(j);
                if (o && o->getName() == "__OrigTexCoord0")
                    return dynamic_cast<osg::Vec2Array*>(o);
            }
            return nullptr;
        }

        // Convert any common float-based TexCoord array (Vec2/Vec3/Vec4) into
        // a Vec2Array baseline; returns nullptr when the type is unsupported.
        static osg::ref_ptr<osg::Vec2Array> toVec2Array(osg::Array* arr)
        {
            if (!arr) return {};
            if (auto* a2 = dynamic_cast<osg::Vec2Array*>(arr))
                return new osg::Vec2Array(*a2);
            osg::ref_ptr<osg::Vec2Array> out = new osg::Vec2Array;
            if (auto* a3 = dynamic_cast<osg::Vec3Array*>(arr))
            {
                out->reserve(a3->size());
                for (const auto& v : *a3) out->push_back(osg::Vec2(v.x(), v.y()));
                return out;
            }
            if (auto* a4 = dynamic_cast<osg::Vec4Array*>(arr))
            {
                out->reserve(a4->size());
                for (const auto& v : *a4) out->push_back(osg::Vec2(v.x(), v.y()));
                return out;
            }
            return {};
        }

        void processGeometry(osg::Geometry* geom)
        {
            if (!geom) return;
            ++geomSeen;
            osg::Array* tcRaw = geom->getTexCoordArray(0);
            // 修改前的 unit-0 数组（深拷贝；原本不存在则为空指针）
            osg::ref_ptr<osg::Array> before = tcRaw
                ? static_cast<osg::Array*>(tcRaw->clone(osg::CopyOp::DEEP_COPY_ARRAYS))
                : nullptr;
            if (!tcRaw || tcRaw->getNumElements() == 0)
            {
                // No UVs at all on unit 0. Try other units first; if none of
                // them carry UVs either, synthesize a planar UV mapping in
                // the geometry's local X/Y bounding box so that the texture
                // (which the user has already applied) can finally be seen
                // and scaled. Without this step, OBJ/STL-style models that
                // ship without UVs sample the texture's (0,0) pixel only.
                osg::Array* alt = nullptr;
                for (unsigned u = 1; u < 8; ++u)
                {
                    if (auto* a = geom->getTexCoordArray(u))
                    {
                        if (a->getNumElements() > 0) { alt = a; break; }
                    }
                }
                if (alt)
                {
                    geom->setTexCoordArray(0, alt);
                    tcRaw = alt;
                }
                else
                {
                    auto* pos = dynamic_cast<osg::Vec3Array*>(geom->getVertexArray());
                    if (!pos || pos->empty()) return;
                    osg::BoundingBox bb;
                    for (const auto& p : *pos) bb.expandBy(p);
                    const float dx = std::max(bb.xMax() - bb.xMin(), 1e-6f);
                    const float dy = std::max(bb.yMax() - bb.yMin(), 1e-6f);
                    osg::ref_ptr<osg::Vec2Array> gen = new osg::Vec2Array;
                    gen->reserve(pos->size());
                    for (const auto& p : *pos)
                    {
                        gen->push_back(osg::Vec2(
                            (p.x() - bb.xMin()) / dx,
                            (p.y() - bb.yMin()) / dy));
                    }
                    geom->setTexCoordArray(0, gen.get());
                    tcRaw = gen.get();
                    ++generatedPlanar;
                }
            }
            ++withTC;

            osg::ref_ptr<osg::Vec2Array> base = findBase(geom);
            if (!base)
            {
                base = toVec2Array(tcRaw);
                if (!base)
                {
                    ++unsupportedTC;
                    return;
                }
                base->setName("__OrigTexCoord0");
                geom->getOrCreateUserDataContainer()->addUserObject(base.get());
            }

            osg::ref_ptr<osg::Vec2Array> next = new osg::Vec2Array;
            next->reserve(base->size());
            for (const auto& uv : *base)
                next->push_back(osg::Vec2(
                    static_cast<float>(uv.x() * su + ou),
                    static_cast<float>(uv.y() * sv + ov)));
            geom->setTexCoordArray(0, next.get());
            geom->dirtyDisplayList();
            geom->dirtyBound();

            // Clear any stale TexMat we may have written in earlier versions
            // so it does not stack on top of the now-baked UV scaling.
            if (auto* ss = geom->getStateSet())
                ss->removeTextureAttribute(0, osg::StateAttribute::TEXMAT);

            // 记录撤销快照（after 直接引用修改后的数组，几何体与命令共同持有）
            UVTransformCommand::GeometryUVSnapshot snap;
            snap.geometry = geom;
            snap.before = before;
            snap.after = geom->getTexCoordArray(0);
            snapshots.push_back(std::move(snap));

            ++touched;
        }

        void apply(osg::Geode& g) override
        {
            // Geode 级 StateSet 同样需要清理陈旧的 TexMat
            if (auto* ss = g.getStateSet())
                ss->removeTextureAttribute(0, osg::StateAttribute::TEXMAT);
            for (unsigned i = 0; i < g.getNumDrawables(); ++i)
                processGeometry(dynamic_cast<osg::Geometry*>(g.getDrawable(i)));
            // 不 traverse：OSG 3.4+ 中 Drawable 继承 Node，traverse 会经由
            // apply(Node&) 的裸 Geometry 分支重复处理同一个几何体（双快照）
        }
        void apply(osg::Node& n) override
        {
            if (auto* ss = n.getStateSet())
                ss->removeTextureAttribute(0, osg::StateAttribute::TEXMAT);
            // 不经过 Geode 的裸 Geometry（如加载器直接挂在 Group 下）
            if (auto* geom = dynamic_cast<osg::Geometry*>(&n))
                processGeometry(geom);
            traverse(n);
        }
    };

    UVScaleVisitor v;
    v.su = su;
    v.sv = sv;
    v.ou = ou;
    v.ov = ov;
    v.identity = isIdentity;
    node->accept(v);

    if (v.touched == 0)
    {
        // Update the inline hint label instead of popping a modal dialog.
        if (m_uvScaleHint)
        {
            m_uvScaleHint->setText(
                QCoreApplication::translate("NodeEditorDock", "No UV coordinates on the target geometry (scanned %1). "
                   "UV scaling has no effect until the model is unwrapped.")
                    .arg(v.geomSeen));
            m_uvScaleHint->show();
        }
        return;
    }

    // Successful path: clear any previous hint.
    if (m_uvScaleHint)
    {
        if (v.generatedPlanar > 0)
        {
            m_uvScaleHint->setText(
                QCoreApplication::translate("NodeEditorDock", "Model has no native UV on %1 geometry; planar UVs were "
                   "auto-generated. Scaling may look stretched on non-planar shapes.")
                    .arg(v.generatedPlanar));
            m_uvScaleHint->show();
        }
        else
        {
            m_uvScaleHint->clear();
            m_uvScaleHint->hide();
        }
    }

    if (m_ctx->view) m_ctx->view->update();

    // 整棵子树的一次 UV 修改 = 一条命令，一次撤销即可完整还原
    if (!v.snapshots.empty())
        m_ctx->undo->push(new UVTransformCommand(std::move(v.snapshots)));

    // 记录本次成功提交的值，供 no-op 抑制使用
    m_uvAppliedSU = su;
    m_uvAppliedSV = sv;
    m_uvAppliedOU = ou;
    m_uvAppliedOV = ov;
    m_uvAppliedValid = true;

    m_ctx->notifyEdited(node);
}

void TexturePage::updateTextureUI()
{
    osg::Node* node = m_ctx->effectiveNode();
    if (!node) return;

    m_updatingTexture = true;

    if (m_uvScaleHint)
    {
        m_uvScaleHint->clear();
        m_uvScaleHint->hide();
    }

    osg::StateSet* ss = node->getStateSet();
    osg::Texture2D* tex = nullptr;
    if (ss)
    {
        tex = dynamic_cast<osg::Texture2D*>(ss->getTextureAttribute(0, osg::StateAttribute::TEXTURE));
    }

    m_textureEnabled->setChecked(tex != nullptr);

    // UV scale (recover by comparing the live TexCoord0 against the
    // baseline cached by applyTextureScale; default to 1,1 when no
    // baseline exists yet). 恢复独立于纹理是否存在：applyTextureScale
    // 直接编辑 unit-0 TexCoord 数组（含纹理挂在 drawable 上的场景），
    // 控件值必须与实际数组同步，否则 undo/redo 后的 resync 会把控件
    // 重置为恒等，下一次提交将基于错误控件值重建 UV。
    double su = 1.0, sv = 1.0;
    struct UVReadVisitor : public osg::NodeVisitor
    {
        double su = 1.0, sv = 1.0;
        double ou = 0.0, ov = 0.0;
        bool done = false;
        UVReadVisitor() : NodeVisitor(NodeVisitor::TRAVERSE_ALL_CHILDREN) {}
        void tryGeometry(osg::Geometry* geom)
        {
            if (done || !geom) return;
            auto* tc = dynamic_cast<osg::Vec2Array*>(geom->getTexCoordArray(0));
            if (!tc || tc->empty()) return;
            auto* udc = geom->getUserDataContainer();
            if (!udc) return;
            osg::Vec2Array* base = nullptr;
            for (unsigned j = 0; j < udc->getNumUserObjects(); ++j)
            {
                osg::Object* o = udc->getUserObject(j);
                if (o && o->getName() == "__OrigTexCoord0")
                {
                    base = dynamic_cast<osg::Vec2Array*>(o);
                    break;
                }
            }
            if (!base || base->empty()) return;
            // tc = base*S + O。分离缩放与偏移需要两个基准值不同的顶点
            // （Δtc = S*Δbase），否则会把偏移误并入缩放；只有单值时
            // 退回比值估算。
            const float bu0 = (*base)[0].x();
            const float bv0 = (*base)[0].y();
            const float tu0 = (*tc)[0].x();
            const float tv0 = (*tc)[0].y();
            bool solvedU = false, solvedV = false;
            for (size_t k = 1; k < base->size() && k < tc->size(); ++k)
            {
                if (!solvedU && std::abs((*base)[k].x() - bu0) > 1e-6f)
                {
                    su = ((*tc)[k].x() - tu0) / ((*base)[k].x() - bu0);
                    ou = tu0 - bu0 * su;
                    solvedU = true;
                }
                if (!solvedV && std::abs((*base)[k].y() - bv0) > 1e-6f)
                {
                    sv = ((*tc)[k].y() - tv0) / ((*base)[k].y() - bv0);
                    ov = tv0 - bv0 * sv;
                    solvedV = true;
                }
                if (solvedU && solvedV) break;
            }
            if (!solvedU)
            {
                for (size_t k = 0; k < base->size() && k < tc->size(); ++k)
                {
                    if (std::abs((*base)[k].x()) > 1e-6f)
                    {
                        su = (*tc)[k].x() / (*base)[k].x();
                        break;
                    }
                }
                ou = tu0 - bu0 * su;
            }
            if (!solvedV)
            {
                for (size_t k = 0; k < base->size() && k < tc->size(); ++k)
                {
                    if (std::abs((*base)[k].y()) > 1e-6f)
                    {
                        sv = (*tc)[k].y() / (*base)[k].y();
                        break;
                    }
                }
                ov = tv0 - bv0 * sv;
            }
            done = true;
        }
        void apply(osg::Geode& g) override
        {
            if (done) return;
            for (unsigned i = 0; i < g.getNumDrawables() && !done; ++i)
            {
                auto* geom = dynamic_cast<osg::Geometry*>(g.getDrawable(i));
                tryGeometry(geom);
            }
            if (!done) traverse(g);
        }
        void apply(osg::Node& n) override
        {
            if (done) return;
            // Same as above: Geometry can be a direct child of a Group in OSG 3.4+.
            if (auto* geom = dynamic_cast<osg::Geometry*>(&n))
                tryGeometry(geom);
            if (!done) traverse(n);
        }
    };
    UVReadVisitor rv;
    node->accept(rv);
    if (rv.done)
    {
        if (rv.su > 0.0) su = rv.su;
        if (rv.sv > 0.0) sv = rv.sv;
        m_textureScaleU->setValue(su);
        m_textureScaleV->setValue(sv);
        m_textureOffsetU->setValue(rv.ou);
        m_textureOffsetV->setValue(rv.ov);
    }
    else
    {
        m_textureScaleU->setValue(1.0);
        m_textureScaleV->setValue(1.0);
        m_textureOffsetU->setValue(0.0);
        m_textureOffsetV->setValue(0.0);
    }

    if (tex)
    {
        m_texturePathEdit->setText(QString::fromStdString(tex->getName()));

        // Wrap mode
        // 注意：osg::Texture 的默认 wrap 是废弃枚举 CLAMP，不能把它误判为
        // Mirror Repeat（否则面板会显示错误值，且后续任一修改都会把纹理
        // 静默改写成 MIRROR，造成用户未预期的镜像平铺）。
        auto wrapIndex = [](osg::Texture::WrapMode w) -> int {
            switch (w)
            {
            case osg::Texture::REPEAT: return 0;
            case osg::Texture::MIRROR: return 2;
            case osg::Texture::CLAMP:
            case osg::Texture::CLAMP_TO_EDGE:
            case osg::Texture::CLAMP_TO_BORDER:
            default: return 1; // 统一归入 Clamp to Edge
            }
        };
        osg::Texture::WrapMode ws = tex->getWrap(osg::Texture::WRAP_S);
        osg::Texture::WrapMode wt = tex->getWrap(osg::Texture::WRAP_T);
        m_wrapSCombo->setCurrentIndex(wrapIndex(ws));
        m_wrapTCombo->setCurrentIndex(wrapIndex(wt));

        // Filter mode
        osg::Texture::FilterMode minF = tex->getFilter(osg::Texture::MIN_FILTER);
        m_filterCombo->setCurrentIndex(minF == osg::Texture::NEAREST ? 0 : (minF == osg::Texture::LINEAR ? 1 : 2));

        // Preview
        osg::Image* img = tex->getImage();
        if (img && img->data())
        {
            QImage::Format fmt = QImage::Format_RGBA8888;
            if (img->getPixelFormat() == GL_RGB) fmt = QImage::Format_RGB888;
            else if (img->getPixelFormat() == GL_RGBA) fmt = QImage::Format_RGBA8888;

            QImage qimg(img->data(), img->s(), img->t(), static_cast<int>(img->getRowStepInBytes()), fmt);
            if (!qimg.isNull())
                m_texturePreview->setPixmap(QPixmap::fromImage(qimg.scaled(128, 128, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
            else
                m_texturePreview->setText(QCoreApplication::translate("NodeEditorDock", "Preview N/A"));
        }
        else
        {
            m_texturePreview->setText(QCoreApplication::translate("NodeEditorDock", "No Preview"));
            m_texturePreview->setPixmap(QPixmap());
        }
    }
    else
    {
        m_texturePathEdit->clear();
        m_texturePreview->setText(QCoreApplication::translate("NodeEditorDock", "No Texture"));
        m_texturePreview->setPixmap(QPixmap());
        m_wrapSCombo->setCurrentIndex(0);
        m_wrapTCombo->setCurrentIndex(0);
        m_filterCombo->setCurrentIndex(2);
    }

    m_updatingTexture = false;
}

namespace {
// 为目标子树中缺少 UV 的 Geometry 规划平面 UV（局部 XY 包围盒归一化）。
// 只收集可撤销快照、不直接改写几何：由 UVTransformCommand::redo 统一应用，
// 保证一次撤销就能连贴图带 UV 一起回滚。
struct PlanarUVPlan
{
    std::vector<UVTransformCommand::GeometryUVSnapshot> snapshots;
    int generated = 0; // 真正新生成（而非借用其他纹理单元）的几何体数量
};

PlanarUVPlan planPlanarTexCoords(osg::Node* node)
{
    PlanarUVPlan plan;
    if (!node) return plan;

    struct Collector : public osg::NodeVisitor
    {
        Collector() : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
        {
            // 隐藏子树也要处理，否则贴图切到可见状态后仍然看不到
            setNodeMaskOverride(0xFFFFFFFFu);
        }

        void handle(osg::Geometry* geom)
        {
            if (!geom) return;
            if (osg::Array* tc = geom->getTexCoordArray(0))
            {
                if (tc->getNumElements() > 0) return; // 已有 UV，保持原样
            }

            osg::ref_ptr<osg::Array> generated;

            // 其他纹理单元上的 UV 借用为 unit 0（与 UV 缩放逻辑一致）
            for (unsigned u = 1; u < 8 && !generated.valid(); ++u)
            {
                if (osg::Array* alt = geom->getTexCoordArray(u))
                {
                    if (alt->getNumElements() > 0) generated = alt;
                }
            }

            if (!generated.valid())
            {
                auto* pos = dynamic_cast<osg::Vec3Array*>(geom->getVertexArray());
                if (!pos || pos->empty()) return;
                osg::BoundingBox bb;
                for (const auto& p : *pos) bb.expandBy(p);
                const float dx = std::max(bb.xMax() - bb.xMin(), 1e-6f);
                const float dy = std::max(bb.yMax() - bb.yMin(), 1e-6f);
                osg::ref_ptr<osg::Vec2Array> gen = new osg::Vec2Array;
                gen->reserve(pos->size());
                for (const auto& p : *pos)
                {
                    gen->push_back(osg::Vec2((p.x() - bb.xMin()) / dx,
                                             (p.y() - bb.yMin()) / dy));
                }
                generated = gen.get();
                ++generatedCount;
            }

            UVTransformCommand::GeometryUVSnapshot snap;
            snap.geometry = geom;
            snap.before = nullptr; // 修改前无 unit-0 UV
            snap.after = generated;
            snapshots.push_back(std::move(snap));
        }

        void apply(osg::Geode& g) override
        {
            for (unsigned i = 0; i < g.getNumDrawables(); ++i)
                handle(dynamic_cast<osg::Geometry*>(g.getDrawable(i)));
            // 不 traverse：避免裸 Geometry 分支重复处理同一个几何体
        }
        void apply(osg::Node& n) override
        {
            if (auto* geom = dynamic_cast<osg::Geometry*>(&n))
                handle(geom);
            traverse(n);
        }

        std::vector<UVTransformCommand::GeometryUVSnapshot> snapshots;
        int generatedCount = 0;
    };

    Collector collector;
    node->accept(collector);
    plan.snapshots = std::move(collector.snapshots);
    plan.generated = collector.generatedCount;
    return plan;
}
} // namespace

void TexturePage::browseTexture()
{
    osg::Node* node = m_ctx->effectiveNode();
    if (!node) return;

    QString filter = QCoreApplication::translate("NodeEditorDock", "Image Files (*.png *.jpg *.jpeg *.bmp *.tga *.tiff *.tif *.gif *.psd);;All Files (*)");
    QString path = QFileDialog::getOpenFileName(this, QCoreApplication::translate("NodeEditorDock", "Select Texture"), QString(), filter);
    if (path.isEmpty()) return;

    osg::ref_ptr<osg::Image> image = osgDB::readImageFile(path.toLocal8Bit().toStdString());
    if (!image.valid())
    {
        bool hasUnicode = false;
        for (const QChar& c : path)
        {
            if (c.unicode() > 127) { hasUnicode = true; break; }
        }
        if (hasUnicode)
        {
            QTemporaryDir tempDir;
            if (tempDir.isValid())
            {
                QString tempPath = tempDir.path() + "/tex_temp." + QFileInfo(path).suffix();
                if (QFile::copy(path, tempPath))
                    image = osgDB::readImageFile(tempPath.toLocal8Bit().toStdString());
            }
        }
    }

    if (!image.valid())
    {
        QMessageBox::warning(this, QCoreApplication::translate("NodeEditorDock", "Error"), QCoreApplication::translate("NodeEditorDock", "Failed to load texture: %1").arg(path));
        return;
    }

    osg::Texture2D* oldTex = nullptr;
    osg::StateSet* ss = node->getOrCreateStateSet();
    oldTex = dynamic_cast<osg::Texture2D*>(ss->getTextureAttribute(0, osg::StateAttribute::TEXTURE));

    osg::ref_ptr<osg::Texture2D> newTex = new osg::Texture2D(image);
    // osgDB 打开文件用本地编码，但节点/纹理内部的字符串约定是 UTF-8，
    // 这个名字会被写进导出的 .mtl/.osg，必须用 UTF-8。
    newTex->setName(path.toUtf8().toStdString());
    newTex->setWrap(osg::Texture::WRAP_S, static_cast<osg::Texture::WrapMode>(m_wrapSCombo->currentData().toInt()));
    newTex->setWrap(osg::Texture::WRAP_T, static_cast<osg::Texture::WrapMode>(m_wrapTCombo->currentData().toInt()));

    int filterIdx = m_filterCombo->currentData().toInt();
    if (filterIdx == 0)
    {
        newTex->setFilter(osg::Texture::MIN_FILTER, osg::Texture::NEAREST);
        newTex->setFilter(osg::Texture::MAG_FILTER, osg::Texture::NEAREST);
    }
    else if (filterIdx == 1)
    {
        newTex->setFilter(osg::Texture::MIN_FILTER, osg::Texture::LINEAR);
        newTex->setFilter(osg::Texture::MAG_FILTER, osg::Texture::LINEAR);
    }
    else
    {
        newTex->setFilter(osg::Texture::MIN_FILTER, osg::Texture::LINEAR_MIPMAP_LINEAR);
        newTex->setFilter(osg::Texture::MAG_FILTER, osg::Texture::LINEAR);
    }

    m_ctx->undo->beginMacro(QCoreApplication::translate("NodeEditorDock", "Change Texture"));
    m_ctx->undo->push(new TextureCommand(node, oldTex, newTex.get()));

    // 模型若完全没有 UV，贴图采样恒为 (0,0)，换成什么图都“看不出变化”。
    // 这里为缺少 UV 的几何体自动生成平面 UV，与贴图放进同一个宏，撤销一次全回滚。
    const PlanarUVPlan uvPlan = planPlanarTexCoords(node);
    if (!uvPlan.snapshots.empty())
        m_ctx->undo->push(new UVTransformCommand(uvPlan.snapshots));
    m_ctx->undo->endMacro();

    if (uvPlan.generated > 0 && m_uvScaleHint)
    {
        m_uvScaleHint->setText(
            QCoreApplication::translate("NodeEditorDock", "Model has no native UV on %1 geometry; planar UVs were "
               "auto-generated. Scaling may look stretched on non-planar shapes.")
                .arg(uvPlan.generated));
        m_uvScaleHint->show();
    }

    m_textureEnabled->setChecked(true);
    updateTextureUI();
}

void TexturePage::removeTexture()
{
    osg::Node* node = m_ctx->effectiveNode();
    if (!node) return;

    osg::StateSet* ss = node->getOrCreateStateSet();
    osg::Texture2D* oldTex = dynamic_cast<osg::Texture2D*>(ss->getTextureAttribute(0, osg::StateAttribute::TEXTURE));

    m_ctx->undo->push(new TextureCommand(node, oldTex, nullptr));
    m_textureEnabled->setChecked(false);
    updateTextureUI();
}

void TexturePage::sync()
{
    updateTextureUI();
}

void TexturePage::invalidateAppliedCache()
{
    m_uvAppliedValid = false;
}

