#pragma once

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLineEdit;
class QPushButton;
class QSpinBox;

// 偏好设置对话框：把散落在 SettingsService 里的用户偏好集中到一处修改。
// 对话框在 accept() 里统一写回 SettingsService，主窗口随后读取各 getter
// 立即应用（主题、撤销上限、按需渲染、最近文件条数），日志目录在下次
// 启动时生效。
class PreferencesDialog : public QDialog
{
    Q_OBJECT

public:
    explicit PreferencesDialog(QWidget* parent = nullptr);

    int     theme() const;
    int     undoLimit() const;
    int     maxRecentFiles() const;
    bool    onDemandRendering() const;
    QString logDirectory() const;

public slots:
    void accept() override;

private slots:
    void browseLogDirectory();
    void restoreDefaults();

private:
    void loadFromSettings();

    QComboBox*   m_themeCombo = nullptr;
    QSpinBox*    m_undoSpin = nullptr;
    QSpinBox*    m_recentSpin = nullptr;
    QCheckBox*   m_onDemandCheck = nullptr;
    QLineEdit*   m_logDirEdit = nullptr;
    QPushButton* m_browseButton = nullptr;
};
