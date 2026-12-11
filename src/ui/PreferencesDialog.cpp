#include "ui/PreferencesDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include "core/SettingsService.h"
#include "ui/ThemeController.h"

namespace
{
// 默认值：与 SettingsService 里的兜底值保持一致
constexpr int kDefaultTheme = static_cast<int>(ThemeController::Dark);
constexpr int kDefaultUndoLimit = 100;
constexpr int kDefaultRecentFiles = 10;
constexpr bool kDefaultOnDemand = true;
} // namespace

PreferencesDialog::PreferencesDialog(QWidget* parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("preferencesDialog"));
    setWindowTitle(tr("Preferences"));
    setModal(true);

    auto* layout = new QVBoxLayout(this);

    // ---- 外观 ----
    auto* appearanceBox = new QGroupBox(tr("Appearance"), this);
    auto* appearanceForm = new QFormLayout(appearanceBox);

    m_themeCombo = new QComboBox(appearanceBox);
    m_themeCombo->setObjectName(QStringLiteral("cmbPreferencesTheme"));
    m_themeCombo->addItem(tr("Dark"), static_cast<int>(ThemeController::Dark));
    m_themeCombo->addItem(tr("Light"), static_cast<int>(ThemeController::Light));
    m_themeCombo->addItem(tr("Nord"), static_cast<int>(ThemeController::Nord));
    m_themeCombo->addItem(tr("Solarized"), static_cast<int>(ThemeController::Solarized));
    appearanceForm->addRow(tr("Theme:"), m_themeCombo);

    layout->addWidget(appearanceBox);

    // ---- 编辑 ----
    auto* editingBox = new QGroupBox(tr("Editing"), this);
    auto* editingForm = new QFormLayout(editingBox);

    m_undoSpin = new QSpinBox(editingBox);
    m_undoSpin->setObjectName(QStringLiteral("spinUndoLimit"));
    m_undoSpin->setRange(5, 1000);
    m_undoSpin->setSingleStep(10);
    m_undoSpin->setToolTip(tr("Simplification and material edits store full snapshots; "
                              "higher values use more memory."));
    editingForm->addRow(tr("Undo steps:"), m_undoSpin);

    m_recentSpin = new QSpinBox(editingBox);
    m_recentSpin->setObjectName(QStringLiteral("spinMaxRecentFiles"));
    m_recentSpin->setRange(0, 50);
    m_recentSpin->setSpecialValueText(tr("Disabled"));
    editingForm->addRow(tr("Recent files:"), m_recentSpin);

    layout->addWidget(editingBox);

    // ---- 渲染 ----
    auto* renderingBox = new QGroupBox(tr("Rendering"), this);
    auto* renderingLayout = new QVBoxLayout(renderingBox);

    m_onDemandCheck = new QCheckBox(tr("On-demand rendering"), renderingBox);
    m_onDemandCheck->setObjectName(QStringLiteral("chkOnDemandRendering"));
    m_onDemandCheck->setToolTip(tr("Stop the render loop while the scene is idle to save GPU "
                                   "time; turn it off when investigating display issues."));
    renderingLayout->addWidget(m_onDemandCheck);

    layout->addWidget(renderingBox);

    // ---- 日志 ----
    auto* loggingBox = new QGroupBox(tr("Logging"), this);
    auto* loggingForm = new QFormLayout(loggingBox);

    auto* logRow = new QWidget(loggingBox);
    auto* logRowLayout = new QHBoxLayout(logRow);
    logRowLayout->setContentsMargins(0, 0, 0, 0);

    m_logDirEdit = new QLineEdit(logRow);
    m_logDirEdit->setObjectName(QStringLiteral("editLogDirectory"));
    m_logDirEdit->setPlaceholderText(tr("Default location (system temp)"));
    m_logDirEdit->setClearButtonEnabled(true);
    logRowLayout->addWidget(m_logDirEdit, 1);

    m_browseButton = new QPushButton(tr("Browse..."), logRow);
    m_browseButton->setObjectName(QStringLiteral("btnBrowseLogDirectory"));
    logRowLayout->addWidget(m_browseButton);

    loggingForm->addRow(tr("Log directory:"), logRow);

    auto* hint = new QLabel(tr("Log directory changes take effect after restart."), loggingBox);
    hint->setObjectName(QStringLiteral("lblLogDirectoryHint"));
    hint->setWordWrap(true);
    loggingForm->addRow(QString(), hint);

    layout->addWidget(loggingBox);
    layout->addStretch(1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    QPushButton* resetButton = buttons->addButton(tr("Restore Defaults"),
                                                  QDialogButtonBox::ResetRole);
    resetButton->setObjectName(QStringLiteral("btnRestoreDefaults"));
    layout->addWidget(buttons);

    connect(buttons, &QDialogButtonBox::accepted, this, &PreferencesDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &PreferencesDialog::reject);
    connect(m_browseButton, &QPushButton::clicked,
            this, &PreferencesDialog::browseLogDirectory);
    connect(resetButton, &QPushButton::clicked, this, &PreferencesDialog::restoreDefaults);

    loadFromSettings();
    setMinimumWidth(460);
}

void PreferencesDialog::loadFromSettings()
{
    const int themeIndex = m_themeCombo->findData(SettingsService::theme());
    m_themeCombo->setCurrentIndex(themeIndex >= 0 ? themeIndex : 0);
    m_undoSpin->setValue(SettingsService::undoLimit());
    m_recentSpin->setValue(SettingsService::maxRecentFiles());
    m_onDemandCheck->setChecked(SettingsService::onDemandRendering());
    m_logDirEdit->setText(SettingsService::logDirectory());
}

int PreferencesDialog::theme() const
{
    const int value = m_themeCombo->currentData().toInt();
    return value;
}

int PreferencesDialog::undoLimit() const
{
    return m_undoSpin->value();
}

int PreferencesDialog::maxRecentFiles() const
{
    return m_recentSpin->value();
}

bool PreferencesDialog::onDemandRendering() const
{
    return m_onDemandCheck->isChecked();
}

QString PreferencesDialog::logDirectory() const
{
    return m_logDirEdit->text().trimmed();
}

void PreferencesDialog::browseLogDirectory()
{
    const QString dir = QFileDialog::getExistingDirectory(
        this, tr("Select Log Directory"), m_logDirEdit->text());
    if (!dir.isEmpty())
        m_logDirEdit->setText(dir);
}

void PreferencesDialog::restoreDefaults()
{
    const int themeIndex = m_themeCombo->findData(kDefaultTheme);
    m_themeCombo->setCurrentIndex(themeIndex >= 0 ? themeIndex : 0);
    m_undoSpin->setValue(kDefaultUndoLimit);
    m_recentSpin->setValue(kDefaultRecentFiles);
    m_onDemandCheck->setChecked(kDefaultOnDemand);
    m_logDirEdit->clear();
}

void PreferencesDialog::accept()
{
    SettingsService::setTheme(theme());
    SettingsService::setUndoLimit(undoLimit());
    SettingsService::setMaxRecentFiles(maxRecentFiles());
    SettingsService::setOnDemandRendering(onDemandRendering());
    SettingsService::setLogDirectory(logDirectory());

    QDialog::accept();
}
