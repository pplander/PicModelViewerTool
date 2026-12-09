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

// NodeEditorDock 的 Transform 标签页。


// ============================================================================
// Transform Tab
// ============================================================================

QWidget* NodeEditorDock::createTransformTab()
{
    QWidget* page = new QWidget;
    QVBoxLayout* layout = new QVBoxLayout(page);
    layout->setContentsMargins(4, 4, 4, 4);

    // Unsupported label (hidden by default - only used for root node with no parent)
    m_transformUnsupportedLabel = new QLabel(tr("Cannot edit transform of the scene root node."));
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
    for (auto* sb : {m_posX, m_posY, m_posZ}) sb->setMinimumWidth(60);
    posLayout->addWidget(m_posX); posLayout->addWidget(m_posY); posLayout->addWidget(m_posZ);
    form->addRow(tr("Position"), posLayout);

    // Rotation (Euler angles in degrees)
    auto rotLayout = new QHBoxLayout;
    m_rotH = new QDoubleSpinBox; m_rotH->setRange(-360, 360); m_rotH->setDecimals(1); m_rotH->setSingleStep(1.0);
    m_rotP = new QDoubleSpinBox; m_rotP->setRange(-360, 360); m_rotP->setDecimals(1); m_rotP->setSingleStep(1.0);
    m_rotR = new QDoubleSpinBox; m_rotR->setRange(-360, 360); m_rotR->setDecimals(1); m_rotR->setSingleStep(1.0);
    for (auto* sb : {m_rotH, m_rotP, m_rotR}) sb->setMinimumWidth(60);
    rotLayout->addWidget(m_rotH); rotLayout->addWidget(m_rotP); rotLayout->addWidget(m_rotR);
    form->addRow(tr("Rotation (H/P/R)"), rotLayout);

    // Scale
    auto scaleLayout = new QHBoxLayout;
    m_scaleX = new QDoubleSpinBox; m_scaleX->setRange(0.01, 999); m_scaleX->setDecimals(3); m_scaleX->setSingleStep(0.1); m_scaleX->setValue(1.0);
    m_scaleY = new QDoubleSpinBox; m_scaleY->setRange(0.01, 999); m_scaleY->setDecimals(3); m_scaleY->setSingleStep(0.1); m_scaleY->setValue(1.0);
    m_scaleZ = new QDoubleSpinBox; m_scaleZ->setRange(0.01, 999); m_scaleZ->setDecimals(3); m_scaleZ->setSingleStep(0.1); m_scaleZ->setValue(1.0);
    for (auto* sb : {m_scaleX, m_scaleY, m_scaleZ}) sb->setMinimumWidth(60);
    scaleLayout->addWidget(m_scaleX); scaleLayout->addWidget(m_scaleY); scaleLayout->addWidget(m_scaleZ);
    form->addRow(tr("Scale"), scaleLayout);

    m_uniformScale = new QCheckBox(tr("Uniform Scale"));
    form->addRow(m_uniformScale);

    m_resetTransformBtn = new QPushButton(tr("Reset Transform"));
    form->addRow(m_resetTransformBtn);

    form->addItem(new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Expanding));

    m_transformScroll->setWidget(m_transformContent);
    layout->addWidget(m_transformScroll);

    // Use editingFinished for SpinBoxes so undo only triggers on Enter/focus-out
    auto onSpinFinished = [this]() {
        if (m_updatingTransform || !m_currentNode.valid()) return;
        applyTransform();
    };
    connect(m_posX, &QDoubleSpinBox::editingFinished, this, onSpinFinished);
    connect(m_posY, &QDoubleSpinBox::editingFinished, this, onSpinFinished);
    connect(m_posZ, &QDoubleSpinBox::editingFinished, this, onSpinFinished);
    connect(m_rotH, &QDoubleSpinBox::editingFinished, this, onSpinFinished);
    connect(m_rotP, &QDoubleSpinBox::editingFinished, this, onSpinFinished);
    connect(m_rotR, &QDoubleSpinBox::editingFinished, this, onSpinFinished);
    connect(m_scaleX, &QDoubleSpinBox::editingFinished, this, [this, onSpinFinished]() {
        if (m_uniformScale->isChecked() && !m_updatingTransform) {
            m_updatingTransform = true;
            m_scaleY->setValue(m_scaleX->value());
            m_scaleZ->setValue(m_scaleX->value());
            m_updatingTransform = false;
        }
        onSpinFinished();
    });
    connect(m_scaleY, &QDoubleSpinBox::editingFinished, this, [this, onSpinFinished]() {
        if (m_uniformScale->isChecked() && !m_updatingTransform) {
            m_updatingTransform = true;
            m_scaleX->setValue(m_scaleY->value());
            m_scaleZ->setValue(m_scaleY->value());
            m_updatingTransform = false;
        }
        onSpinFinished();
    });
    connect(m_scaleZ, &QDoubleSpinBox::editingFinished, this, [this, onSpinFinished]() {
        if (m_uniformScale->isChecked() && !m_updatingTransform) {
            m_updatingTransform = true;
            m_scaleX->setValue(m_scaleZ->value());
            m_scaleY->setValue(m_scaleZ->value());
            m_updatingTransform = false;
        }
        onSpinFinished();
    });
    connect(m_resetTransformBtn, &QPushButton::clicked, this, [this]() {
        if (!m_currentNode.valid()) return;
        osg::Node* transformNode = getEffectiveTransformNode();
        if (!transformNode) return;
        osg::MatrixTransform* mt = dynamic_cast<osg::MatrixTransform*>(transformNode);
        osg::PositionAttitudeTransform* pat = dynamic_cast<osg::PositionAttitudeTransform*>(transformNode);
        if (mt)
            m_undoStack->push(new TransformCommand(mt, osg::Matrix::identity()));
        else if (pat)
            m_undoStack->push(new PATCommand(pat, osg::Vec3(0,0,0), osg::Quat(), osg::Vec3(1,1,1)));
        updateTransformUI();
    });

    // Initially hidden until a node is selected
    m_transformContent->hide();
    m_transformUnsupportedLabel->hide();

    return page;
}

osg::Node* NodeEditorDock::getEffectiveTransformNode() const
{
    osg::Node* node = effectiveNode();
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

void NodeEditorDock::updateTransformUI()
{
    osg::Node* node = effectiveNode();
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

void NodeEditorDock::applyTransform()
{
    osg::Node* node = effectiveNode();
    if (!node) return;

    osg::Vec3 pos(m_posX->value(), m_posY->value(), m_posZ->value());
    double h = osg::DegreesToRadians(m_rotH->value());
    double p = osg::DegreesToRadians(m_rotP->value());
    double r = osg::DegreesToRadians(m_rotR->value());
    osg::Vec3 scale(m_scaleX->value(), m_scaleY->value(), m_scaleZ->value());

    osg::Quat rot;
    rot.makeRotate(h, osg::Vec3(0, 0, 1), p, osg::Vec3(0, 1, 0), r, osg::Vec3(1, 0, 0));

    osg::Node* transformNode = getEffectiveTransformNode();

    if (transformNode)
    {
        // Apply directly to the effective transform node (may be the node itself or its parent)
        osg::MatrixTransform* mt = dynamic_cast<osg::MatrixTransform*>(transformNode);
        osg::PositionAttitudeTransform* pat = dynamic_cast<osg::PositionAttitudeTransform*>(transformNode);

        if (mt)
        {
            osg::Matrix newMatrix = osg::Matrix::scale(scale) *
                                    osg::Matrix::rotate(rot) *
                                    osg::Matrix::translate(pos);
            m_undoStack->push(new TransformCommand(mt, newMatrix));
        }
        else if (pat)
        {
            m_undoStack->push(new PATCommand(pat, pos, rot, scale));
        }
    }
    else
    {
        // Non-transform node without qualifying transform parent: auto-wrap with a MatrixTransform
        if (node->getNumParents() == 0) return;

        osg::Group* parent = node->getParent(0);
        auto* wrapCmd = new WrapNodeCommand(parent, node);
        osg::MatrixTransform* wrapper = wrapCmd->getWrapper();

        // Push wrap command first (it replaces child with wrapper in the scene graph)
        m_undoStack->push(wrapCmd);

        // Then apply the transform to the wrapper
        osg::Matrix newMatrix = osg::Matrix::scale(scale) *
                                osg::Matrix::rotate(rot) *
                                osg::Matrix::translate(pos);
        m_undoStack->push(new TransformCommand(wrapper, newMatrix));

        // Update current node to the wrapper
        m_currentNode = wrapper;
        emit nodeEdited(wrapper);
    }
}

