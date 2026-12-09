#pragma once

#include <QDialog>
#include <QWidget>
#include <QListWidget>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QProgressBar>
#include <QLabel>
#include <QTabWidget>
#include <QPair>

class QThread;
class ConvertWorker;

// 单个可复用的“源文件 + 输出格式 + 输出目录”面板。
class ConvertPanel : public QWidget
{
    Q_OBJECT

public:
    // formats: (显示名, 扩展名) 列表；openFilters: “添加文件”对话框过滤器；
    // dirFilters: “添加目录”递归扫描的扩展名通配符
    ConvertPanel(const QList<QPair<QString, QString>>& formats,
                 const QStringList& openFilters,
                 const QStringList& dirFilters,
                 QWidget* parent = nullptr);

    QStringList files() const;
    QString     currentFormatExt() const;
    QString     outputDir() const;
    bool        isReady() const;

    void setBusy(bool busy);
    void retranslateUI();
    void resetFormats(const QList<QPair<QString, QString>>& formats);

signals:
    void inputsChanged();

private slots:
    void onAddFiles();
    void onAddDirectory();
    void onRemoveSelected();
    void onClear();
    void onBrowseOutputDir();

private:
    QListWidget* m_fileList = nullptr;
    QPushButton* m_addFilesBtn = nullptr;
    QPushButton* m_addDirBtn = nullptr;
    QPushButton* m_removeBtn = nullptr;
    QPushButton* m_clearBtn = nullptr;

    QLabel*      m_formatLabelText = nullptr;
    QComboBox*   m_formatCombo = nullptr;
    QLabel*      m_outputDirLabelText = nullptr;
    QLineEdit*   m_outputDirEdit = nullptr;
    QPushButton* m_browseBtn = nullptr;

    QStringList m_openFilters;
    QStringList m_dirFilters;
};

// 批量格式转换对话框（模型 / 图片 / 矢量 / 栅格）。
// 转换在独立线程执行，关闭或取消都不会阻塞界面。
class BatchConvertDialog : public QDialog
{
    Q_OBJECT

public:
    explicit BatchConvertDialog(QWidget* parent = nullptr);
    ~BatchConvertDialog() override;

    void retranslateUI();

protected:
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private slots:
    void updateConvertButton();
    void startConversion();
    void cancelConversion();

    void onWorkerProgress(int current, int total, const QString& fileName);
    void onWorkerFinished(int okCount, int failCount, const QStringList& failures);

private:
    enum TabIndex
    {
        TabModel = 0,
        TabImage,
        TabVector,
        TabRaster
    };

    void          setupUI();
    ConvertPanel* currentPanel() const;
    void          setBusy(bool busy);
    void          stopWorkerThread();

    QTabWidget* m_tabs = nullptr;
    ConvertPanel* m_modelPanel = nullptr;
    ConvertPanel* m_imagePanel = nullptr;
    ConvertPanel* m_vectorPanel = nullptr;
    ConvertPanel* m_rasterPanel = nullptr;

    QProgressBar* m_progressBar = nullptr;
    QLabel*       m_statusLabel = nullptr;
    QPushButton*  m_convertBtn = nullptr;
    QPushButton*  m_cancelBtn = nullptr;
    QPushButton*  m_closeBtn = nullptr;

    QThread*       m_thread = nullptr;
    ConvertWorker* m_worker = nullptr;
    bool           m_converting = false;
};
