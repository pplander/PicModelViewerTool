#include "ui/RenderImageDialog.h"

#include <QFormLayout>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QComboBox>
#include <QSpinBox>
#include <QLineEdit>
#include <QLabel>
#include <QPushButton>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QSignalBlocker>
#include <QEvent>

namespace
{
struct SizePreset
{
    int width;
    int height;
    const char* label;   // 尺寸本身不翻译，只有 Custom 需要 tr()
};

const SizePreset kPresets[] = {
    { 1280,  720, "1280 x 720 (HD)" },
    { 1920, 1080, "1920 x 1080 (Full HD)" },
    { 2560, 1440, "2560 x 1440 (QHD)" },
    { 3840, 2160, "3840 x 2160 (4K UHD)" },
};
constexpr int kPresetCount = static_cast<int>(sizeof(kPresets) / sizeof(kPresets[0]));
constexpr int kCustomIndex = kPresetCount;

// 递归清空布局：子布局的条目会随布局一起析构，但里面的控件必须手动删，
// 否则语言切换重建后旧控件仍挂在对话框上（看起来像重影）
void clearLayout(QLayout* layout)
{
    while (QLayoutItem* item = layout->takeAt(0))
    {
        if (QWidget* widget = item->widget())
            delete widget;
        else if (QLayout* child = item->layout())
            clearLayout(child);
        delete item;   // 子布局的 item 就是布局本身，已在上一步清空
    }
}
} // namespace

RenderImageDialog::RenderImageDialog(QWidget* parent)
    : QDialog(parent)
{
    buildUi();
}

int RenderImageDialog::supersampleFactor() const
{
    static const int kFactors[] = { 1, 2, 3 };
    const int index = (m_sampleIndex >= 0 && m_sampleIndex < 3) ? m_sampleIndex : 0;
    return kFactors[index];
}

void RenderImageDialog::setFilePath(const QString& path)
{
    m_path = path;
    if (m_pathEdit)
        m_pathEdit->setText(path);
}

void RenderImageDialog::changeEvent(QEvent* event)
{
    if (event && event->type() == QEvent::LanguageChange)
        buildUi();
    QDialog::changeEvent(event);
}

void RenderImageDialog::buildUi()
{
    setWindowTitle(tr("Render Image"));

    auto* root = qobject_cast<QVBoxLayout*>(layout());
    if (!root)
    {
        root = new QVBoxLayout(this);
    }
    else
    {
        // 语言切换：清掉旧控件后重建，输入值通过成员变量保留
        clearLayout(root);
    }
    root->setSpacing(8);

    auto* form = new QFormLayout;
    form->setSpacing(6);

    m_presetCombo = new QComboBox(this);
    for (const SizePreset& preset : kPresets)
        m_presetCombo->addItem(QString::fromLatin1(preset.label));
    m_presetCombo->addItem(tr("Custom"));
    form->addRow(tr("Preset:"), m_presetCombo);

    m_widthSpin = new QSpinBox(this);
    m_widthSpin->setRange(16, 16384);
    m_widthSpin->setValue(m_width);
    form->addRow(tr("Width:"), m_widthSpin);

    m_heightSpin = new QSpinBox(this);
    m_heightSpin->setRange(16, 16384);
    m_heightSpin->setValue(m_height);
    form->addRow(tr("Height:"), m_heightSpin);

    m_backgroundCombo = new QComboBox(this);
    m_backgroundCombo->addItem(tr("White"));
    m_backgroundCombo->addItem(tr("Transparent"));
    m_backgroundCombo->addItem(tr("Current background"));
    m_backgroundCombo->setCurrentIndex(m_backgroundMode);
    form->addRow(tr("Background:"), m_backgroundCombo);

    m_sampleCombo = new QComboBox(this);
    m_sampleCombo->addItem(tr("Off (fast)"));
    m_sampleCombo->addItem(tr("2x supersampling"));
    m_sampleCombo->addItem(tr("3x supersampling"));
    m_sampleCombo->setCurrentIndex(m_sampleIndex);
    form->addRow(tr("Anti-aliasing:"), m_sampleCombo);

    root->addLayout(form);

    auto* pathRow = new QHBoxLayout;
    pathRow->addWidget(new QLabel(tr("File:"), this));
    m_pathEdit = new QLineEdit(m_path, this);
    m_pathEdit->setPlaceholderText(tr("Image file to save"));
    pathRow->addWidget(m_pathEdit, 1);
    auto* browse = new QPushButton(tr("Browse..."), this);
    pathRow->addWidget(browse);
    root->addLayout(pathRow);

    auto* buttons = new QDialogButtonBox(this);
    buttons->addButton(tr("Render"), QDialogButtonBox::AcceptRole);
    buttons->addButton(QDialogButtonBox::Cancel);
    root->addWidget(buttons);

    // ---- 状态同步 ----
    connect(m_presetCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (index < 0 || index >= kPresetCount)
            return;   // Custom：由尺寸输入框决定
        const QSignalBlocker blockW(m_widthSpin);
        const QSignalBlocker blockH(m_heightSpin);
        m_widthSpin->setValue(kPresets[index].width);
        m_heightSpin->setValue(kPresets[index].height);
        m_width = kPresets[index].width;
        m_height = kPresets[index].height;
    });

    auto syncSize = [this]() {
        if (!m_widthSpin || !m_heightSpin)
            return;
        m_width = m_widthSpin->value();
        m_height = m_heightSpin->value();
        if (!m_presetCombo)
            return;
        int match = kCustomIndex;
        for (int i = 0; i < kPresetCount; ++i)
        {
            if (kPresets[i].width == m_width && kPresets[i].height == m_height)
            {
                match = i;
                break;
            }
        }
        const QSignalBlocker blocker(m_presetCombo);
        m_presetCombo->setCurrentIndex(match);
    };
    connect(m_widthSpin, &QSpinBox::valueChanged, this, [syncSize](int) { syncSize(); });
    connect(m_heightSpin, &QSpinBox::valueChanged, this, [syncSize](int) { syncSize(); });

    connect(m_backgroundCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        m_backgroundMode = index;
    });

    connect(m_sampleCombo, &QComboBox::currentIndexChanged, this, [this](int index) {
        m_sampleIndex = index;
    });

    connect(m_pathEdit, &QLineEdit::textChanged, this, [this](const QString& text) {
        m_path = text;
    });

    connect(browse, &QPushButton::clicked, this, &RenderImageDialog::browseForPath);
    connect(buttons, &QDialogButtonBox::accepted, this, &RenderImageDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &RenderImageDialog::reject);

    // 让预设下拉显示当前尺寸对应的条目（重建 UI 时同样适用）
    syncSize();
    setMinimumWidth(440);
}

void RenderImageDialog::browseForPath()
{
    const QString filter = tr("PNG Image (*.png);;JPEG Image (*.jpg);;All Files (*)");
    const QString chosen = QFileDialog::getSaveFileName(
        this, tr("Save Rendered Image"), m_path, filter);
    if (chosen.isEmpty())
        return;

    m_path = chosen;
    if (m_pathEdit)
        m_pathEdit->setText(chosen);
}
