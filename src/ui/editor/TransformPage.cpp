#include "ui/editor/TransformPage.h"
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

// Transform 页：位置 / 旋转 / 缩放编辑，含实时预览与防抖提交。


// ============================================================================
// Transform Page
// ============================================================================

TransformPage::TransformPage(NodeEditorContext* ctx, QWidget* parent)
    : QWidget(parent)
    , m_ctx(ctx)
{
    QVBoxLayout* layout = new QVBoxLayout(this);
    layout->setContentsMargins(4, 4, 4, 4);

    // Unsupported label (hidden by default - only used for root node with no parent)
    m_transformUnsupportedLabel = new QLabel(QCoreApplication::translate("NodeEditorDock", "Cannot edit transform of the scene root node."));
    m_transformUnsupportedLabel->setWordWrap(true);
    m_transformUnsupportedLabel->setAlignment(Qt::AlignCenter);
    m_transformUnsupportedLabel->hide();
    layout->addWidget(m_transformUnsupportedLabel);

    // Scroll area for transform controls
    m_transformScroll = new QScrollArea;
    m_transformScroll->setWidgetResizable(true);
    m_transformScroll->setFrameShape(QFrame::NoFrame);
    m_transformContent = new QWidget;
    QFormLayout* form = new QFormLayout(m_transformContent);
    form->setContentsMargins(4, 4, 4, 4);

    // Position
    auto posLayout = new QHBoxLayout;
    m_posX = new QDoubleSpinBox; m_posX->setRange(-9999, 9999); m_posX->setDecimals(3); m_posX->setSingleStep(0.1);
    m_posY = new QDoubleSpinBox; m_posY->setRange(-9999, 9999); m_posY->setDecimals(3); m_posY->setSingleStep(0.1);
    m_posZ = new QDoubleSpinBox; m_posZ->setRange(-9999, 9999); m_posZ->setDecimals(3); m_posZ->setSingleStep(0.1);
    m_posX->setObjectName(QStringLiteral("spinPosX"));
    m_posY->setObjectName(QStringLiteral("spinPosY"));
    m_posZ->setObjectName(QStringLiteral("spinPosZ"));
    for (auto* sb : {m_posX, m_posY, m_posZ}) sb->setMinimumWidth(60);
    posLayout->addWidget(m_posX); posLayout->addWidget(m_posY); posLayout->addWidget(m_posZ);
    form->addRow(QCoreApplication::translate("NodeEditorDock", "Position"), posLayout);

    // Rotation (Euler angles in degrees)
    auto rotLayout = new QHBoxLayout;
    m_rotH = new QDoubleSpinBox; m_rotH->setRange(-360, 360); m_rotH->setDecimals(1); m_rotH->setSingleStep(1.0);
    m_rotP = new QDoubleSpinBox; m_rotP->setRange(-360, 360); m_rotP->setDecimals(1); m_rotP->setSingleStep(1.0);
    m_rotR = new QDoubleSpinBox; m_rotR->setRange(-360, 360); m_rotR->setDecimals(1); m_rotR->setSingleStep(1.0);
    m_rotH->setObjectName(QStringLiteral("spinRotH"));
    m_rotP->setObjectName(QStringLiteral("spinRotP"));
    m_rotR->setObjectName(QStringLiteral("spinRotR"));
    for (auto* sb : {m_rotH, m_rotP, m_rotR}) sb->setMinimumWidth(60);
    rotLayout->addWidget(m_rotH); rotLayout->addWidget(m_rotP); rotLayout->addWidget(m_rotR);
    form->addRow(QCoreApplication::translate("NodeEditorDock", "Rotation (H/P/R)"), rotLayout);

    // Scale
    auto scaleLayout = new QHBoxLayout;
    m_scaleX = new QDoubleSpinBox; m_scaleX->setRange(0.01, 999); m_scaleX->setDecimals(3); m_scaleX->setSingleStep(0.1); m_scaleX->setValue(1.0);
    m_scaleY = new QDoubleSpinBox; m_scaleY->setRange(0.01, 999); m_scaleY->setDecimals(3); m_scaleY->setSingleStep(0.1); m_scaleY->setValue(1.0);
    m_scaleZ = new QDoubleSpinBox; m_scaleZ->setRange(0.01, 999); m_scaleZ->setDecimals(3); m_scaleZ->setSingleStep(0.1); m_scaleZ->setValue(1.0);
    m_scaleX->setObjectName(QStringLiteral("spinScaleX"));
    m_scaleY->setObjectName(QStringLiteral("spinScaleY"));
    m_scaleZ->setObjectName(QStringLiteral("spinScaleZ"));
    for (auto* sb : {m_scaleX, m_scaleY, m_scaleZ}) sb->setMinimumWidth(60);
    scaleLayout->addWidget(m_scaleX); scaleLayout->addWidget(m_scaleY); scaleLayout->addWidget(m_scaleZ);
    form->addRow(QCoreApplication::translate("NodeEditorDock", "Scale"), scaleLayout);

    m_uniformScale = new QCheckBox(QCoreApplication::translate("NodeEditorDock", "Uniform Scale"));
    m_uniformScale->setObjectName(QStringLiteral("chkUniformScale"));
    form->addRow(m_uniformScale);

    m_resetTransformBtn = new QPushButton(QCoreApplication::translate("NodeEditorDock", "Reset Transform"));
    m_resetTransformBtn->setObjectName(QStringLiteral("btnResetTransform"));
    form->addRow(m_resetTransformBtn);

    form->addItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));

    m_transformScroll->setWidget(m_transformContent);
    layout->addWidget(m_transformScroll);

    // 实时预览：valueChanged 就地修改场景图（不产生撤销记录），
    // 300ms 防抖定时器统一提交；editingFinished 立即提交。
    connect(m_posX, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double) { onTransformControlChanged(); });
    connect(m_posY, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double) { onTransformControlChanged(); });
    connect(m_posZ, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double) { onTransformControlChanged(); });
    connect(m_rotH, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double) { onTransformControlChanged(); });
    connect(m_rotP, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double) { onTransformControlChanged(); });
    connect(m_rotR, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this](double) { onTransformControlChanged(); });

    // Uniform Scale：任意轴修改时同步另外两轴（与实时预览联动）
    auto syncUniformScale = [this](double v, QDoubleSpinBox* other1, QDoubleSpinBox* other2) {
        if (m_uniformScale->isChecked() && !m_updatingTransform) {
            m_updatingTransform = true;
            other1->setValue(v);
            other2->setValue(v);
            m_updatingTransform = false;
        }
        onTransformControlChanged();
    };
    connect(m_scaleX, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this, syncUniformScale](double v) { syncUniformScale(v, m_scaleY, m_scaleZ); });
    connect(m_scaleY, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this, syncUniformScale](double v) { syncUniformScale(v, m_scaleX, m_scaleZ); });
    connect(m_scaleZ, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [this, syncUniformScale](double v) { syncUniformScale(v, m_scaleX, m_scaleY); });

    for (auto* sb : {m_posX, m_posY, m_posZ, m_rotH, m_rotP, m_rotR,
                     m_scaleX, m_scaleY, m_scaleZ})
        connect(sb, &QDoubleSpinBox::editingFinished, this, &TransformPage::commitTransformEdit);

    connect(m_resetTransformBtn, &QPushButton::clicked, this, [this]() {
        if (!m_ctx->hasTarget()) return;
        // 先提交未决的实时预览，避免旧快照与重置互相干扰
        commitTransformEdit();

        osg::Node* transformNode = getEffectiveTransformNode();
        if (!transformNode) return;  // 自动包裹场景隐含状态即单位变换，无需操作

        if (auto* mt = dynamic_cast<osg::MatrixTransform*>(transformNode))
        {
            const osg::Matrix oldMatrix = mt->getMatrix();
            if (oldMatrix.isIdentity()) return;  // no-op 抑制
            m_ctx->undo->push(new TransformCommand(mt, oldMatrix, osg::Matrix::identity()));
        }
        else if (auto* pat = dynamic_cast<osg::PositionAttitudeTransform*>(transformNode))
        {
            const osg::Vec3d oldPos = pat->getPosition();
            const osg::Quat oldAtt = pat->getAttitude();
            const osg::Vec3d oldScale = pat->getScale();
            const osg::Vec3d zero(0.0, 0.0, 0.0);
            const osg::Vec3d ones(1.0, 1.0, 1.0);
            // no-op 抑制：当前已是单位变换时重置不产生撤销条目
            if (oldPos.length2() < 1e-12 && (oldAtt - osg::Quat()).length() < 1e-4 &&
                (oldScale - ones).length() < 1e-4)
                return;
            m_ctx->undo->push(new PATCommand(pat, oldPos, oldAtt, oldScale,
                                             zero, osg::Quat(), ones));
        }
        updateTransformUI();
        if (m_ctx->view) m_ctx->view->update();
    });

    // Initially hidden until a node is selected
    m_transformContent->hide();
    m_transformUnsupportedLabel->hide();

    // 实时预览的防抖提交定时器：300ms 内的连续修改合并为一条撤销命令
    m_transformPreviewTimer = new QTimer(this);
    m_transformPreviewTimer->setSingleShot(true);
    m_transformPreviewTimer->setInterval(300);
    connect(m_transformPreviewTimer, &QTimer::timeout, this, &TransformPage::commitTransformEdit);
}

osg::Node* TransformPage::getEffectiveTransformNode() const
{
    osg::Node* node = m_ctx->effectiveNode();
    if (!node) return nullptr;

    // If the node itself is a transform type, edit it directly
    if (dynamic_cast<osg::MatrixTransform*>(node) ||
        dynamic_cast<osg::PositionAttitudeTransform*>(node))
    {
        return node;
    }

    // Check if parent is a transform with only this one real child
    // (exclude highlight overlay nodes from child count)
    if (node->getNumParents() > 0)
    {
        osg::Group* parent = node->getParent(0);
        bool parentIsTransform = (dynamic_cast<osg::MatrixTransform*>(parent) ||
                                  dynamic_cast<osg::PositionAttitudeTransform*>(parent));

        if (parentIsTransform)
        {
            int realChildCount = 0;
            for (unsigned int i = 0; i < parent->getNumChildren(); ++i)
            {
                if (parent->getChild(i)->getNodeMask() != OSGWidget::HIGHLIGHT_NODE_MASK)
                    realChildCount++;
            }

            if (realChildCount == 1)
            {
                return parent;
            }
        }
    }

    // No effective transform node - will need to auto-wrap
    return nullptr;
}

void TransformPage::updateTransformUI()
{
    osg::Node* node = m_ctx->effectiveNode();
    if (!node)
    {
        m_transformContent->hide();
        m_transformUnsupportedLabel->hide();
        return;
    }

    // Get the effective transform node (may be the node itself or its parent)
    osg::Node* transformNode = getEffectiveTransformNode();

    if (!transformNode)
    {
        if (node->getNumParents() == 0)
        {
            // Root node without parent cannot be wrapped
            m_transformContent->hide();
            m_transformUnsupportedLabel->show();
            return;
        }
        // Non-transform node without qualifying transform parent: show identity values, will auto-wrap on apply
        m_transformContent->show();
        m_transformUnsupportedLabel->hide();

        m_updatingTransform = true;
        m_posX->setValue(0); m_posY->setValue(0); m_posZ->setValue(0);
        m_rotH->setValue(0); m_rotP->setValue(0); m_rotR->setValue(0);
        m_scaleX->setValue(1); m_scaleY->setValue(1); m_scaleZ->setValue(1);
        m_updatingTransform = false;
        return;
    }

    m_transformContent->show();
    m_transformUnsupportedLabel->hide();

    osg::MatrixTransform* mt = dynamic_cast<osg::MatrixTransform*>(transformNode);
    osg::PositionAttitudeTransform* pat = dynamic_cast<osg::PositionAttitudeTransform*>(transformNode);

    m_updatingTransform = true;

    if (mt)
    {
        osg::Matrix m = mt->getMatrix();
        osg::Vec3 t, s;
        osg::Quat r, so;
        m.decompose(t, r, s, so);

        m_posX->setValue(t.x()); m_posY->setValue(t.y()); m_posZ->setValue(t.z());
        m_scaleX->setValue(s.x()); m_scaleY->setValue(s.y()); m_scaleZ->setValue(s.z());

        double heading, pitch, roll;
        double sinp = 2.0 * (r.w() * r.y() - r.z() * r.x());
        if (fabs(sinp) >= 1.0)
            pitch = copysign(osg::PI / 2.0, sinp);
        else
            pitch = asin(sinp);
        heading = atan2(2.0 * (r.w() * r.z() + r.x() * r.y()), 1.0 - 2.0 * (r.y() * r.y() + r.z() * r.z()));
        roll = atan2(2.0 * (r.w() * r.x() + r.y() * r.z()), 1.0 - 2.0 * (r.x() * r.x() + r.y() * r.y()));

        m_rotH->setValue(osg::RadiansToDegrees(heading));
        m_rotP->setValue(osg::RadiansToDegrees(pitch));
        m_rotR->setValue(osg::RadiansToDegrees(roll));
    }
    else if (pat)
    {
        osg::Vec3 pos = pat->getPosition();
        osg::Vec3 scale = pat->getScale();
        osg::Quat rot = pat->getAttitude();

        m_posX->setValue(pos.x()); m_posY->setValue(pos.y()); m_posZ->setValue(pos.z());
        m_scaleX->setValue(scale.x()); m_scaleY->setValue(scale.y()); m_scaleZ->setValue(scale.z());

        double heading, pitch, roll;
        double sinp = 2.0 * (rot.w() * rot.y() - rot.z() * rot.x());
        if (fabs(sinp) >= 1.0)
            pitch = copysign(osg::PI / 2.0, sinp);
        else
            pitch = asin(sinp);
        heading = atan2(2.0 * (rot.w() * rot.z() + rot.x() * rot.y()), 1.0 - 2.0 * (rot.y() * rot.y() + rot.z() * rot.z()));
        roll = atan2(2.0 * (rot.w() * rot.x() + rot.y() * rot.z()), 1.0 - 2.0 * (rot.x() * rot.x() + rot.y() * rot.y()));

        m_rotH->setValue(osg::RadiansToDegrees(heading));
        m_rotP->setValue(osg::RadiansToDegrees(pitch));
        m_rotR->setValue(osg::RadiansToDegrees(roll));
    }

    m_updatingTransform = false;
}

namespace {
// 四元数 q 与 -q 表示同一旋转，两者都视为等价
bool rotationNearEqual(const osg::Quat& a, const osg::Quat& b, double eps)
{
    return (a - b).length() < eps || (a + b).length() < eps;
}
} // namespace

void TransformPage::collectTransformValues(osg::Vec3& pos, osg::Quat& rot, osg::Vec3& scale) const
{
    pos.set(m_posX->value(), m_posY->value(), m_posZ->value());
    scale.set(m_scaleX->value(), m_scaleY->value(), m_scaleZ->value());
    rot.makeRotate(osg::DegreesToRadians(m_rotH->value()), osg::Vec3(0, 0, 1),
                   osg::DegreesToRadians(m_rotP->value()), osg::Vec3(0, 1, 0),
                   osg::DegreesToRadians(m_rotR->value()), osg::Vec3(1, 0, 0));
}

void TransformPage::captureTransformUndoSnapshot()
{
    osg::Node* transformNode = getEffectiveTransformNode();
    m_transformUndoIsPAT = false;
    if (auto* mt = dynamic_cast<osg::MatrixTransform*>(transformNode))
    {
        m_transformUndoMatrix = mt->getMatrix();
        osg::Vec3 t, s;
        osg::Quat r, so;
        m_transformUndoMatrix.decompose(t, r, s, so);
        m_transformUndoPos = t;
        m_transformUndoAtt = r;
        m_transformUndoScale = s;
    }
    else if (auto* pat = dynamic_cast<osg::PositionAttitudeTransform*>(transformNode))
    {
        m_transformUndoIsPAT = true;
        m_transformUndoPos = pat->getPosition();
        m_transformUndoAtt = pat->getAttitude();
        m_transformUndoScale = pat->getScale();
    }
    else
    {
        // 无有效变换节点（提交时将自动包裹）：旧状态即单位变换
        m_transformUndoMatrix = osg::Matrix::identity();
        m_transformUndoPos.set(0.0, 0.0, 0.0);
        m_transformUndoAtt = osg::Quat();
        m_transformUndoScale.set(1.0, 1.0, 1.0);
    }
    m_transformUndoCaptured = true;
}

void TransformPage::onTransformControlChanged()
{
    if (m_updatingTransform || !m_ctx->hasTarget()) return;
    if (!m_ctx->effectiveNode()) return;

    // 首次修改时捕获预览前的旧状态；之后的连续修改沿用同一快照
    if (!m_transformUndoCaptured)
        captureTransformUndoSnapshot();

    osg::Vec3 pos, scale;
    osg::Quat rot;
    collectTransformValues(pos, rot, scale);

    // 实时预览：就地修改场景图（不产生撤销记录），防抖定时器统一提交
    osg::Node* transformNode = getEffectiveTransformNode();
    if (auto* mt = dynamic_cast<osg::MatrixTransform*>(transformNode))
    {
        mt->setMatrix(osg::Matrix::scale(scale) * osg::Matrix::rotate(rot) *
                      osg::Matrix::translate(pos));
    }
    else if (auto* pat = dynamic_cast<osg::PositionAttitudeTransform*>(transformNode))
    {
        pat->setPosition(pos);
        pat->setAttitude(rot);
        pat->setScale(scale);
    }
    // 无有效变换节点：预览不做就地修改，自动包裹发生在提交阶段

    m_transformPreviewDirty = true;
    if (m_transformPreviewTimer) m_transformPreviewTimer->start();
    if (m_ctx->view) m_ctx->view->update();
}

void TransformPage::commitTransformEdit()
{
    if (!m_transformPreviewDirty || !m_transformUndoCaptured) return;

    // 先清掉待提交标记再 push：push 同步触发的场景树刷新会经
    // nodeSelected -> setNode() -> flushPendingEdits() 重入本函数，
    // 标记未清会重复产生撤销命令直至栈溢出。
    m_transformPreviewDirty = false;
    m_transformUndoCaptured = false;

    osg::Node* node = m_ctx->effectiveNode();
    if (!node)
        return;

    osg::Vec3 pos, scale;
    osg::Quat rot;
    collectTransformValues(pos, rot, scale);

    // 与预览前快照比较：等价则就地恢复旧状态，不产生空撤销条目
    const double eps = 1e-4;
    const bool unchanged = (pos - m_transformUndoPos).length() < eps &&
                           (scale - m_transformUndoScale).length() < eps &&
                           rotationNearEqual(rot, m_transformUndoAtt, eps);

    osg::Node* transformNode = getEffectiveTransformNode();

    if (unchanged)
    {
        if (auto* mt = dynamic_cast<osg::MatrixTransform*>(transformNode))
            mt->setMatrix(m_transformUndoMatrix);
        else if (auto* pat = dynamic_cast<osg::PositionAttitudeTransform*>(transformNode))
        {
            pat->setPosition(m_transformUndoPos);
            pat->setAttitude(m_transformUndoAtt);
            pat->setScale(m_transformUndoScale);
        }
        // 自动包裹场景：预览期间未修改场景图，无需处理
    }
    else if (auto* mt = dynamic_cast<osg::MatrixTransform*>(transformNode))
    {
        const osg::Matrix newMatrix = osg::Matrix::scale(scale) *
                                      osg::Matrix::rotate(rot) *
                                      osg::Matrix::translate(pos);
        m_ctx->undo->push(new TransformCommand(mt, m_transformUndoMatrix, newMatrix));
    }
    else if (auto* pat = dynamic_cast<osg::PositionAttitudeTransform*>(transformNode))
    {
        m_ctx->undo->push(new PATCommand(pat, m_transformUndoPos, m_transformUndoAtt,
                                         m_transformUndoScale, pos, rot, scale));
    }
    else
    {
        // 自动包裹 + 应用变换合并为一条宏命令，一次撤销即可完整还原
        if (node->getNumParents() == 0)
            return;

        osg::Group* parent = node->getParent(0);
        const osg::Matrix newMatrix = osg::Matrix::scale(scale) *
                                      osg::Matrix::rotate(rot) *
                                      osg::Matrix::translate(pos);

        m_ctx->undo->beginMacro(QCoreApplication::translate("NodeEditorDock", "Edit Transform"));
        auto* wrapCmd = new WrapNodeCommand(parent, node);
        m_ctx->undo->push(wrapCmd);
        osg::MatrixTransform* wrapper = wrapCmd->getWrapper();
        m_ctx->undo->push(new TransformCommand(wrapper, osg::Matrix::identity(), newMatrix));
        m_ctx->undo->endMacro();

        // 撤销包裹时回退编辑目标到原始节点
        m_ctx->setWrapUndoTarget(node);
        m_ctx->setCurrentNode(wrapper);
        m_ctx->notifyEdited(wrapper);
    }

    updateTransformUI();
    if (m_ctx->view) m_ctx->view->update();
}

void TransformPage::sync()
{
    updateTransformUI();
}

void TransformPage::flushPending()
{
    commitTransformEdit();
}

