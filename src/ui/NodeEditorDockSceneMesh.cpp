#include "ui/NodeEditorDock.h"
#include "render/OSGWidget.h"
#include "commands/EditCommand.h"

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

// NodeEditorDock 的 Scene / Mesh 标签页（含网格焊接与重建辅助）。

// ============================================================================
// Scene Tab
// ============================================================================

QWidget* NodeEditorDock::createSceneTab()
{
    QWidget* page = new QWidget;
    QVBoxLayout* layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 4, 4, 4);

    // Light settings group
    QGroupBox* lightGroup = new QGroupBox(tr("Light Settings"));
    QVBoxLayout* lightLayout = new QVBoxLayout(lightGroup);

    m_lightEnabledCheck = new QCheckBox(tr("Enable Lighting"));
    m_lightEnabledCheck->setChecked(true);
    connect(m_lightEnabledCheck, &QCheckBox::stateChanged, this, [this](int state) {
        if (m_updatingScene || !m_osgWidget) return;
        m_osgWidget->setLightEnabled(state == Qt::Checked);
    });
    lightLayout->addWidget(m_lightEnabledCheck);

    m_sceneTwoSidedCheck = new QCheckBox(tr("Two-sided Lighting"));
    m_sceneTwoSidedCheck->setChecked(true);
    connect(m_sceneTwoSidedCheck, &QCheckBox::stateChanged, this, [this](int state) {
        if (m_updatingScene || !m_osgWidget) return;
        m_osgWidget->setTwoSidedLighting(state == Qt::Checked);
    });
    lightLayout->addWidget(m_sceneTwoSidedCheck);

    // Light colors
    QFormLayout* colorLayout = new QFormLayout();

    m_lightAmbientBtn = new QPushButton;
    m_lightAmbientBtn->setMinimumHeight(26);
    connect(m_lightAmbientBtn, &QPushButton::clicked, this, [this]() {
        if (m_updatingScene || !m_osgWidget) return;
        osg::Vec4 c = m_osgWidget->ambientColor();
        QColor color = QColorDialog::getColor(QColor(int(c.r()*255), int(c.g()*255), int(c.b()*255)), this, tr("Select Ambient Color"));
        if (color.isValid())
        {
            m_osgWidget->setAmbientColor(osg::Vec4(color.redF(), color.greenF(), color.blueF(), 1.0f));
            setLightColorButton(m_lightAmbientBtn, color);
        }
    });
    colorLayout->addRow(tr("Ambient:"), m_lightAmbientBtn);

    m_lightDiffuseBtn = new QPushButton;
    m_lightDiffuseBtn->setMinimumHeight(26);
    connect(m_lightDiffuseBtn, &QPushButton::clicked, this, [this]() {
        if (m_updatingScene || !m_osgWidget) return;
        osg::Vec4 c = m_osgWidget->diffuseColor();
        QColor color = QColorDialog::getColor(QColor(int(c.r()*255), int(c.g()*255), int(c.b()*255)), this, tr("Select Diffuse Color"));
        if (color.isValid())
        {
            m_osgWidget->setDiffuseColor(osg::Vec4(color.redF(), color.greenF(), color.blueF(), 1.0f));
            setLightColorButton(m_lightDiffuseBtn, color);
        }
    });
    colorLayout->addRow(tr("Diffuse:"), m_lightDiffuseBtn);

    m_lightSpecularBtn = new QPushButton;
    m_lightSpecularBtn->setMinimumHeight(26);
    connect(m_lightSpecularBtn, &QPushButton::clicked, this, [this]() {
        if (m_updatingScene || !m_osgWidget) return;
        osg::Vec4 c = m_osgWidget->specularColor();
        QColor color = QColorDialog::getColor(QColor(int(c.r()*255), int(c.g()*255), int(c.b()*255)), this, tr("Select Specular Color"));
        if (color.isValid())
        {
            m_osgWidget->setSpecularColor(osg::Vec4(color.redF(), color.greenF(), color.blueF(), 1.0f));
            setLightColorButton(m_lightSpecularBtn, color);
        }
    });
    colorLayout->addRow(tr("Specular:"), m_lightSpecularBtn);

    lightLayout->addLayout(colorLayout);

    // Light position
    QGroupBox* posGroup = new QGroupBox(tr("Light Position"));
    QFormLayout* posLayout = new QFormLayout(posGroup);

    m_lightPosX = new QDoubleSpinBox;
    m_lightPosX->setRange(-100, 100); m_lightPosX->setSingleStep(0.1); m_lightPosX->setValue(1.0);
    m_lightPosY = new QDoubleSpinBox;
    m_lightPosY->setRange(-100, 100); m_lightPosY->setSingleStep(0.1); m_lightPosY->setValue(1.0);
    m_lightPosZ = new QDoubleSpinBox;
    m_lightPosZ->setRange(-100, 100); m_lightPosZ->setSingleStep(0.1); m_lightPosZ->setValue(1.0);

    auto onLightPosChanged = [this]() {
        if (m_updatingScene || !m_osgWidget) return;
        m_osgWidget->setLightPosition(osg::Vec4(
            m_lightPosX->value(), m_lightPosY->value(), m_lightPosZ->value(), 0.0f));
    };
    connect(m_lightPosX, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, onLightPosChanged);
    connect(m_lightPosY, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, onLightPosChanged);
    connect(m_lightPosZ, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, onLightPosChanged);

    posLayout->addRow("X:", m_lightPosX);
    posLayout->addRow("Y:", m_lightPosY);
    posLayout->addRow("Z:", m_lightPosZ);

    lightLayout->addWidget(posGroup);
    layout->addWidget(lightGroup);

    // Background color
    QGroupBox* bgGroup = new QGroupBox(tr("Background"));
    QHBoxLayout* bgLayout = new QHBoxLayout(bgGroup);
    m_bgColorBtn = new QPushButton;
    m_bgColorBtn->setMinimumHeight(26);
    connect(m_bgColorBtn, &QPushButton::clicked, this, [this]() {
        if (m_updatingScene || !m_osgWidget) return;
        osg::Vec4 c = m_osgWidget->backgroundColor();
        QColor color = QColorDialog::getColor(QColor(int(c.r()*255), int(c.g()*255), int(c.b()*255)), this, tr("Select Background Color"));
        if (color.isValid())
        {
            m_osgWidget->setBackgroundColor(osg::Vec4(color.redF(), color.greenF(), color.blueF(), 1.0f));
            setLightColorButton(m_bgColorBtn, color);
        }
    });
    bgLayout->addWidget(new QLabel(tr("Color:")));
    bgLayout->addWidget(m_bgColorBtn);
    bgLayout->addStretch();
    layout->addWidget(bgGroup);

    layout->addStretch();

    return page;
}

void NodeEditorDock::syncSceneUI()
{
    if (!m_osgWidget) return;

    m_updatingScene = true;

    m_lightEnabledCheck->setChecked(m_osgWidget->isLightEnabled());
    m_sceneTwoSidedCheck->setChecked(m_osgWidget->isTwoSidedLighting());

    osg::Vec4 ambient = m_osgWidget->ambientColor();
    osg::Vec4 diffuse = m_osgWidget->diffuseColor();
    osg::Vec4 specular = m_osgWidget->specularColor();
    osg::Vec4 bg = m_osgWidget->backgroundColor();

    setLightColorButton(m_lightAmbientBtn, QColor(int(ambient.r()*255), int(ambient.g()*255), int(ambient.b()*255)));
    setLightColorButton(m_lightDiffuseBtn, QColor(int(diffuse.r()*255), int(diffuse.g()*255), int(diffuse.b()*255)));
    setLightColorButton(m_lightSpecularBtn, QColor(int(specular.r()*255), int(specular.g()*255), int(specular.b()*255)));
    setLightColorButton(m_bgColorBtn, QColor(int(bg.r()*255), int(bg.g()*255), int(bg.b()*255)));

    osg::Vec4 pos = m_osgWidget->lightPosition();
    m_lightPosX->setValue(pos.x());
    m_lightPosY->setValue(pos.y());
    m_lightPosZ->setValue(pos.z());

    m_updatingScene = false;
}

void NodeEditorDock::setLightColorButton(QPushButton* btn, const QColor& color)
{
    // Widget-level stylesheet takes priority over application-level QSS theme
    QString textColor = (color.red() + color.green() + color.blue()) / 3 < 128 ? "white" : "black";
    btn->setStyleSheet(
        QString("QPushButton { background-color: %1; color: %2; "
                "border: 1px solid #666; border-radius: 3px; padding: 2px 6px; }"
                "QPushButton:hover { border: 2px solid #aaa; }")
            .arg(color.name(QColor::HexArgb), textColor));
    btn->setText(QString("%1, %2, %3").arg(color.red()).arg(color.green()).arg(color.blue()));
}

// ============================================================================
// Mesh Tab - mesh simplification (decimation) for the selected subtree
// ============================================================================

namespace {
// Collect all Geode nodes under a given root.
class GeodeCollector : public osg::NodeVisitor
{
public:
    GeodeCollector() : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN) {}
    void apply(osg::Geode& g) override { geodes.push_back(&g); traverse(g); }
    std::vector<osg::ref_ptr<osg::Geode>> geodes;
};

// Sum vertex / triangle stats for all Geometry drawables under a node.
struct MeshStats { unsigned vertices = 0; unsigned triangles = 0; };
MeshStats computeStats(osg::Node* root)
{
    MeshStats s;
    if (!root) return s;
    GeodeCollector c; root->accept(c);
    for (auto& geode : c.geodes) {
        for (unsigned i = 0; i < geode->getNumDrawables(); ++i) {
            auto* geom = dynamic_cast<osg::Geometry*>(geode->getDrawable(i));
            if (!geom) continue;
            auto* va = dynamic_cast<osg::Vec3Array*>(geom->getVertexArray());
            if (va) s.vertices += static_cast<unsigned>(va->size());
            for (unsigned p = 0; p < geom->getNumPrimitiveSets(); ++p) {
                osg::PrimitiveSet* ps = geom->getPrimitiveSet(p);
                if (!ps) continue;
                GLenum mode = ps->getMode();
                unsigned n = ps->getNumIndices();
                if (mode == GL_TRIANGLES) s.triangles += n / 3;
                else if (mode == GL_TRIANGLE_STRIP || mode == GL_TRIANGLE_FAN) s.triangles += (n >= 3 ? n - 2 : 0);
            }
        }
    }
    return s;
}
} // namespace

namespace {
struct WeldResult { bool welded = false; std::size_t before = 0; std::size_t after = 0; };
// Weld coincident vertices into a shared-index mesh so that SmoothingVisitor
// can actually average normals across faces meeting at the same position.
// Without this step, geometry with unshared vertices (each triangle owning 3
// independent vertices) yields face normals regardless of the crease angle.
// Lossy across UV/Color seams: only the first occurrence's attributes are kept.
WeldResult weldGeometryVertices(osg::Geometry& geom, double epsilon = 1e-5)
{
    WeldResult r;
    auto* posArr = dynamic_cast<osg::Vec3Array*>(geom.getVertexArray());
    if (!posArr || posArr->empty()) return r;
    r.before = posArr->size();

    auto* tcArr  = dynamic_cast<osg::Vec2Array*>(geom.getTexCoordArray(0));
    auto* colArr = dynamic_cast<osg::Vec4Array*>(geom.getColorArray());
    const bool keepTC  = tcArr  && tcArr->size()  == posArr->size();
    const bool keepCol = colArr && colArr->size() == posArr->size()
        && geom.getColorBinding() == osg::Geometry::BIND_PER_VERTEX;

    const double inv = 1.0 / epsilon;
    auto quant = [inv](float x) -> long long {
        return static_cast<long long>(std::llround(double(x) * inv));
    };

    std::map<std::tuple<long long, long long, long long>, unsigned> indexMap;
    osg::ref_ptr<osg::Vec3Array> newPos = new osg::Vec3Array;
    osg::ref_ptr<osg::Vec2Array> newTC;
    osg::ref_ptr<osg::Vec4Array> newCol;
    if (keepTC)  newTC  = new osg::Vec2Array;
    if (keepCol) newCol = new osg::Vec4Array;
    std::vector<unsigned> remap(posArr->size(), 0u);

    for (unsigned i = 0; i < posArr->size(); ++i) {
        const osg::Vec3& v = (*posArr)[i];
        auto key = std::make_tuple(quant(v.x()), quant(v.y()), quant(v.z()));
        auto it = indexMap.find(key);
        if (it != indexMap.end()) {
            remap[i] = it->second;
        } else {
            unsigned newIdx = static_cast<unsigned>(newPos->size());
            newPos->push_back(v);
            if (newTC)  newTC ->push_back((*tcArr)[i]);
            if (newCol) newCol->push_back((*colArr)[i]);
            indexMap[key] = newIdx;
            remap[i] = newIdx;
        }
    }

    // No reduction -> already shared; still rebuild a unified GL_TRIANGLES
    // index buffer so SmoothingVisitor sees a consistent indexed mesh.
    r.after = newPos->size();
    if (newPos->size() == posArr->size()) {
        r.welded = false;
    } else {
        r.welded = true;
    }

    // Rebuild a single GL_TRIANGLES index buffer from all primitive sets.
    osg::ref_ptr<osg::DrawElementsUInt> idx = new osg::DrawElementsUInt(GL_TRIANGLES);
    for (unsigned p = 0; p < geom.getNumPrimitiveSets(); ++p) {
        osg::PrimitiveSet* ps = geom.getPrimitiveSet(p);
        if (!ps) continue;
        const GLenum mode = ps->getMode();
        const unsigned n  = ps->getNumIndices();
        if (mode == GL_TRIANGLES) {
            for (unsigned i = 0; i + 2 < n; i += 3) {
                idx->push_back(remap[ps->index(i)]);
                idx->push_back(remap[ps->index(i + 1)]);
                idx->push_back(remap[ps->index(i + 2)]);
            }
        } else if (mode == GL_TRIANGLE_STRIP) {
            for (unsigned i = 0; i + 2 < n; ++i) {
                unsigned a = ps->index(i), b = ps->index(i + 1), c = ps->index(i + 2);
                if (i & 1u) std::swap(b, c);
                idx->push_back(remap[a]);
                idx->push_back(remap[b]);
                idx->push_back(remap[c]);
            }
        } else if (mode == GL_TRIANGLE_FAN) {
            if (n >= 3) {
                unsigned a = ps->index(0);
                for (unsigned i = 1; i + 1 < n; ++i) {
                    idx->push_back(remap[a]);
                    idx->push_back(remap[ps->index(i)]);
                    idx->push_back(remap[ps->index(i + 1)]);
                }
            }
        }
        // Other modes (lines/points) are dropped here.
    }

    geom.removePrimitiveSet(0, geom.getNumPrimitiveSets());
    geom.addPrimitiveSet(idx.get());
    geom.setVertexArray(newPos.get());
    if (newTC)  geom.setTexCoordArray(0, newTC.get());
    if (newCol) geom.setColorArray(newCol.get(), osg::Array::BIND_PER_VERTEX);
    geom.setNormalArray(nullptr); // force SmoothingVisitor to rebuild
    return r;
}
} // namespace

QWidget* NodeEditorDock::createMeshTab()
{
    QWidget* page = new QWidget;
    QVBoxLayout* layout = new QVBoxLayout(page);
    layout->setContentsMargins(8, 8, 8, 8);
    layout->setSpacing(8);

    // Group: Statistics
    QGroupBox* statsGroup = new QGroupBox(tr("Mesh Statistics"));
    QVBoxLayout* statsLayout = new QVBoxLayout(statsGroup);
    m_meshStatsLabel = new QLabel(tr("No node selected"));
    m_meshStatsLabel->setWordWrap(true);
    statsLayout->addWidget(m_meshStatsLabel);
    layout->addWidget(statsGroup);

    // Group: Simplify
    QGroupBox* simpGroup = new QGroupBox(tr("Simplify"));
    QFormLayout* simpForm = new QFormLayout(simpGroup);
    simpForm->setContentsMargins(4, 4, 4, 4);

    auto* ratioRow = new QHBoxLayout;
    m_simplifyRatioSlider = new QSlider(Qt::Horizontal);
    m_simplifyRatioSlider->setRange(5, 100);
    m_simplifyRatioSlider->setValue(100);
    m_simplifyRatioSpin = new QSpinBox;
    m_simplifyRatioSpin->setRange(5, 100);
    m_simplifyRatioSpin->setSingleStep(5);
    m_simplifyRatioSpin->setSuffix(QStringLiteral("%"));
    m_simplifyRatioSpin->setValue(100);
    m_simplifyRatioSpin->setMinimumWidth(70);
    ratioRow->addWidget(m_simplifyRatioSlider, 1);
    ratioRow->addWidget(m_simplifyRatioSpin);
    simpForm->addRow(tr("Target Ratio"), ratioRow);

    // Real-time target estimate (updates as the slider moves)
    m_simplifyTargetLabel = new QLabel(tr("Target: -"));
    m_simplifyTargetLabel->setWordWrap(true);
    m_simplifyTargetLabel->setStyleSheet("color: #2a8; font-weight: bold;");
    simpForm->addRow(m_simplifyTargetLabel);

    m_recomputeNormalsCheck = new QCheckBox(tr("Recompute smooth normals after simplify"));
    m_recomputeNormalsCheck->setChecked(true);
    simpForm->addRow(m_recomputeNormalsCheck);

    m_simplifyApplyBtn = new QPushButton(tr("Apply Simplify"));
    simpForm->addRow(m_simplifyApplyBtn);

    layout->addWidget(simpGroup);

    // Group: Normals
    QGroupBox* normGroup = new QGroupBox(tr("Normals"));
    QVBoxLayout* normLayout = new QVBoxLayout(normGroup);
    auto* normHint = new QLabel(tr("Recompute smooth per-vertex normals to fix shading artifacts."));
    normHint->setWordWrap(true);
    normHint->setStyleSheet("color: #888;");
    normLayout->addWidget(normHint);
    m_recomputeNormalsBtn = new QPushButton(tr("Recompute Normals"));
    normLayout->addWidget(m_recomputeNormalsBtn);
    layout->addWidget(normGroup);

    layout->addStretch();

    // Connections (slider <-> spin both in integer percent)
    connect(m_simplifyRatioSlider, &QSlider::valueChanged, this, [this](int v) {
        if (m_simplifyRatioSpin->value() != v) {
            m_simplifyRatioSpin->blockSignals(true);
            m_simplifyRatioSpin->setValue(v);
            m_simplifyRatioSpin->blockSignals(false);
        }
        updateSimplifyTarget();
    });
    connect(m_simplifyRatioSpin, QOverload<int>::of(&QSpinBox::valueChanged), this, [this](int v) {
        if (m_simplifyRatioSlider->value() != v) {
            m_simplifyRatioSlider->blockSignals(true);
            m_simplifyRatioSlider->setValue(v);
            m_simplifyRatioSlider->blockSignals(false);
        }
        updateSimplifyTarget();
    });
    connect(m_simplifyApplyBtn, &QPushButton::clicked, this, &NodeEditorDock::applySimplify);
    connect(m_recomputeNormalsBtn, &QPushButton::clicked, this, &NodeEditorDock::recomputeNormals);

    return page;
}

void NodeEditorDock::updateMeshUI()
{
    osg::Node* node = effectiveNode();
    if (!node) {
        m_meshStatsLabel->setText(tr("No node selected"));
        m_simplifyApplyBtn->setEnabled(false);
        m_recomputeNormalsBtn->setEnabled(false);
        m_currentVertices = 0;
        m_currentTriangles = 0;
        updateSimplifyTarget();
        return;
    }
    MeshStats s = computeStats(node);
    m_currentVertices = s.vertices;
    m_currentTriangles = s.triangles;
    m_meshStatsLabel->setText(tr("Vertices: %1\nTriangles: %2")
                              .arg(s.vertices).arg(s.triangles));
    m_simplifyApplyBtn->setEnabled(s.triangles > 0);
    m_recomputeNormalsBtn->setEnabled(s.triangles > 0);
    updateSimplifyTarget();
}

void NodeEditorDock::updateSimplifyTarget()
{
    if (!m_simplifyTargetLabel) return;
    if (m_currentTriangles == 0) {
        m_simplifyTargetLabel->setText(tr("Target: -"));
        return;
    }
    const int pct = m_simplifyRatioSpin->value();
    const double ratio = pct / 100.0;
    const unsigned tgtV = static_cast<unsigned>(std::llround(double(m_currentVertices)  * ratio));
    const unsigned tgtT = static_cast<unsigned>(std::llround(double(m_currentTriangles) * ratio));
    m_simplifyTargetLabel->setText(
        tr("Target: ~%1 vertices, ~%2 triangles (%3%)")
            .arg(tgtV).arg(tgtT).arg(pct));
}

void NodeEditorDock::applySimplify()
{
    osg::Node* node = effectiveNode();
    if (!node) return;

    const float ratio = static_cast<float>(m_simplifyRatioSpin->value()) / 100.0f;
    if (ratio >= 0.999f) {
        QMessageBox::information(this, tr("Simplify"), tr("Ratio is 100%, nothing to simplify."));
        return;
    }

    // Collect Geodes under the selected subtree
    GeodeCollector collector;
    node->accept(collector);
    if (collector.geodes.empty()) {
        QMessageBox::information(this, tr("Simplify"), tr("Selected node contains no geometry."));
        return;
    }

    // Build snapshots: per-Geode list of original drawables + simplified clones
    std::vector<SimplifyCommand::GeodeSnapshot> snapshots;
    snapshots.reserve(collector.geodes.size());

    osgUtil::Simplifier simplifier(ratio);
    const bool recomputeNormals = m_recomputeNormalsCheck && m_recomputeNormalsCheck->isChecked();
    int simplifiedCount = 0;

    for (auto& geode : collector.geodes) {
        SimplifyCommand::GeodeSnapshot snap;
        snap.geode = geode.get();
        for (unsigned i = 0; i < geode->getNumDrawables(); ++i) {
            osg::Drawable* d = geode->getDrawable(i);
            snap.originals.push_back(d);
            auto* geom = dynamic_cast<osg::Geometry*>(d);
            if (!geom) {
                // non-geometry drawable: keep as-is in simplified list
                snap.simplified.push_back(d);
                continue;
            }
            // Deep-copy geometry then simplify the copy in place
            osg::ref_ptr<osg::Geometry> clone = dynamic_cast<osg::Geometry*>(
                geom->clone(osg::CopyOp::DEEP_COPY_ARRAYS | osg::CopyOp::DEEP_COPY_PRIMITIVES));
            if (clone.valid()) {
                clone->accept(simplifier);
                if (recomputeNormals) {
                    // Weld coincident vertices first so SmoothingVisitor can
                    // actually average normals across shared faces (otherwise
                    // unshared vertices yield face normals regardless of
                    // crease angle). Then rebuild per-vertex normals with the
                    // maximum crease angle and invalidate GL caches.
                    weldGeometryVertices(*clone);
                    clone->setNormalArray(nullptr);
                    osg::ref_ptr<osg::Geode> tmp = new osg::Geode;
                    tmp->addDrawable(clone.get());
                    osgUtil::SmoothingVisitor sv;
                    sv.setCreaseAngle(osg::PI);
                    tmp->accept(sv);
                    tmp->removeDrawables(0, tmp->getNumDrawables());
                    clone->dirtyDisplayList();
                    clone->dirtyBound();
                }
                snap.simplified.push_back(clone.get());
                ++simplifiedCount;
            } else {
                snap.simplified.push_back(d);
            }
        }
        if (!snap.originals.empty()) snapshots.push_back(std::move(snap));
    }

    if (simplifiedCount == 0) {
        QMessageBox::information(this, tr("Simplify"), tr("No geometry available to simplify."));
        return;
    }

    m_undoStack->push(new SimplifyCommand(std::move(snapshots), ratio));
    updateMeshUI();

    emit nodeEdited(node);
}

void NodeEditorDock::recomputeNormals()
{
    osg::Node* node = effectiveNode();
    if (!node) return;

    GeodeCollector collector;
    node->accept(collector);
    if (collector.geodes.empty()) {
        QMessageBox::information(this, tr("Recompute Normals"), tr("Selected node contains no geometry."));
        return;
    }

    std::vector<SimplifyCommand::GeodeSnapshot> snapshots;
    snapshots.reserve(collector.geodes.size());
    int processed = 0;
    int weldedCount = 0;
    std::size_t totalBefore = 0;
    std::size_t totalAfter  = 0;

    for (auto& geode : collector.geodes) {
        SimplifyCommand::GeodeSnapshot snap;
        snap.geode = geode.get();
        for (unsigned i = 0; i < geode->getNumDrawables(); ++i) {
            osg::Drawable* d = geode->getDrawable(i);
            snap.originals.push_back(d);
            auto* geom = dynamic_cast<osg::Geometry*>(d);
            if (!geom) {
                snap.simplified.push_back(d);
                continue;
            }
            osg::ref_ptr<osg::Geometry> clone = dynamic_cast<osg::Geometry*>(
                geom->clone(osg::CopyOp::DEEP_COPY_ARRAYS | osg::CopyOp::DEEP_COPY_PRIMITIVES));
            if (clone.valid()) {
                // Weld coincident vertices first to allow real per-vertex
                // smoothing across shared faces, then rebuild normals.
                WeldResult wr = weldGeometryVertices(*clone);
                if (wr.welded) ++weldedCount;
                totalBefore += wr.before;
                totalAfter  += (wr.welded ? wr.after : wr.before);
                clone->setNormalArray(nullptr);
                osg::ref_ptr<osg::Geode> tmp = new osg::Geode;
                tmp->addDrawable(clone.get());
                osgUtil::SmoothingVisitor sv;
                sv.setCreaseAngle(osg::PI);
                tmp->accept(sv);
                tmp->removeDrawables(0, tmp->getNumDrawables());
                clone->dirtyDisplayList();
                clone->dirtyBound();
                snap.simplified.push_back(clone.get());
                ++processed;
            } else {
                snap.simplified.push_back(d);
            }
        }
        if (!snap.originals.empty()) snapshots.push_back(std::move(snap));
    }

    if (processed == 0) {
        QMessageBox::information(this, tr("Recompute Normals"), tr("No geometry available to process."));
        return;
    }

    m_undoStack->push(new SimplifyCommand(std::move(snapshots), tr("Recompute Normals")));
    updateMeshUI();
    emit nodeEdited(node);

    QMessageBox::information(this, tr("Recompute Normals"),
        tr("Processed %1 geometry, welded %2 (vertices: %3 \u2192 %4).")
            .arg(processed).arg(weldedCount)
            .arg(static_cast<qulonglong>(totalBefore))
            .arg(static_cast<qulonglong>(totalAfter)));
}

