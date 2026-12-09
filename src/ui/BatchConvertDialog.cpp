#include "ui/BatchConvertDialog.h"

#include "converter/ConvertWorker.h"
#include "converter/ImageConverter.h"
#include "converter/ModelConverter.h"
#include "converter/RasterConverter.h"
#include "converter/VectorConverter.h"
#include "core/FormatRegistry.h"
#include "core/SettingsService.h"
#include "loader/ModelLoader.h"

#include <QCloseEvent>
#include <QDirIterator>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QMessageBox>
#include <QThread>
#include <QVBoxLayout>

// ============================================================
//                        ConvertPanel
// ============================================================

ConvertPanel::ConvertPanel(const QList<QPair<QString, QString>>& formats,
                           const QStringList& openFilters,
                           const QStringList& dirFilters,
                           QWidget* parent)
    : QWidget(parent)
    , m_openFilters(openFilters)
    , m_dirFilters(dirFilters)
{
    QVBoxLayout* layout = new QVBoxLayout(this);

    QGroupBox* sourceGroup = new QGroupBox(tr("Source Files"));
    QVBoxLayout* sourceLayout = new QVBoxLayout(sourceGroup);
    m_fileList = new QListWidget;
    m_fileList->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_fileList->setAlternatingRowColors(true);
    sourceLayout->addWidget(m_fileList);

    QHBoxLayout* btns = new QHBoxLayout;
    m_addFilesBtn = new QPushButton(tr("Add Files..."));
    m_addDirBtn   = new QPushButton(tr("Add Directory..."));
    m_removeBtn   = new QPushButton(tr("Remove"));
    m_clearBtn    = new QPushButton(tr("Clear"));
    btns->addWidget(m_addFilesBtn);
    btns->addWidget(m_addDirBtn);
    btns->addWidget(m_removeBtn);
    btns->addWidget(m_clearBtn);
    btns->addStretch();
    sourceLayout->addLayout(btns);
    layout->addWidget(sourceGroup);

    QGroupBox* outputGroup = new QGroupBox(tr("Output Settings"));
    QVBoxLayout* outputLayout = new QVBoxLayout(outputGroup);

    QHBoxLayout* formatRow = new QHBoxLayout;
    m_formatLabelText = new QLabel(tr("Output Format:"));
    formatRow->addWidget(m_formatLabelText);
    m_formatCombo = new QComboBox;
    formatRow->addWidget(m_formatCombo);
    formatRow->addStretch();
    outputLayout->addLayout(formatRow);

    QHBoxLayout* dirRow = new QHBoxLayout;
    m_outputDirLabelText = new QLabel(tr("Output Directory:"));
    dirRow->addWidget(m_outputDirLabelText);
    m_outputDirEdit = new QLineEdit;
    m_browseBtn = new QPushButton(tr("Browse..."));
    dirRow->addWidget(m_outputDirEdit);
    dirRow->addWidget(m_browseBtn);
    outputLayout->addLayout(dirRow);

    layout->addWidget(outputGroup);

    resetFormats(formats);

    connect(m_addFilesBtn, &QPushButton::clicked, this, &ConvertPanel::onAddFiles);
    connect(m_addDirBtn,   &QPushButton::clicked, this, &ConvertPanel::onAddDirectory);
    connect(m_removeBtn,   &QPushButton::clicked, this, &ConvertPanel::onRemoveSelected);
    connect(m_clearBtn,    &QPushButton::clicked, this, &ConvertPanel::onClear);
    connect(m_browseBtn,   &QPushButton::clicked, this, &ConvertPanel::onBrowseOutputDir);
    connect(m_outputDirEdit, &QLineEdit::textChanged, this, [this](const QString&) { emit inputsChanged(); });
    connect(m_formatCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
            this, [this](int) { emit inputsChanged(); });
}

void ConvertPanel::resetFormats(const QList<QPair<QString, QString>>& formats)
{
    m_formatCombo->blockSignals(true);
    m_formatCombo->clear();
    for (const auto& kv : formats)
        m_formatCombo->addItem(kv.first, kv.second);   // user data = 扩展名
    if (m_formatCombo->count() > 0)
        m_formatCombo->setCurrentIndex(0);
    m_formatCombo->blockSignals(false);
    emit inputsChanged();
}

QStringList ConvertPanel::files() const
{
    QStringList list;
    list.reserve(m_fileList->count());
    for (int i = 0; i < m_fileList->count(); ++i)
        list << m_fileList->item(i)->text();
    return list;
}

QString ConvertPanel::currentFormatExt() const
{
    return m_formatCombo->currentData().toString();
}

QString ConvertPanel::outputDir() const
{
    return m_outputDirEdit->text().trimmed();
}

bool ConvertPanel::isReady() const
{
    return m_fileList->count() > 0
        && !currentFormatExt().isEmpty()
        && !outputDir().isEmpty();
}

void ConvertPanel::setBusy(bool busy)
{
    m_addFilesBtn->setEnabled(!busy);
    m_addDirBtn->setEnabled(!busy);
    m_removeBtn->setEnabled(!busy);
    m_clearBtn->setEnabled(!busy);
    m_fileList->setEnabled(!busy);
    m_formatCombo->setEnabled(!busy);
    m_outputDirEdit->setEnabled(!busy);
    m_browseBtn->setEnabled(!busy);
}

void ConvertPanel::retranslateUI()
{
    m_addFilesBtn->setText(tr("Add Files..."));
    m_addDirBtn->setText(tr("Add Directory..."));
    m_removeBtn->setText(tr("Remove"));
    m_clearBtn->setText(tr("Clear"));
    m_browseBtn->setText(tr("Browse..."));
    m_formatLabelText->setText(tr("Output Format:"));
    m_outputDirLabelText->setText(tr("Output Directory:"));
}

void ConvertPanel::onAddFiles()
{
    const QString startDir = SettingsService::lastDirectory(QStringLiteral("convert"));
    const QStringList files = QFileDialog::getOpenFileNames(this, tr("Select Files"),
                                                            startDir,
                                                            m_openFilters.join(QStringLiteral(";;")));
    for (const QString& f : files)
    {
        if (m_fileList->findItems(f, Qt::MatchExactly).isEmpty())
            m_fileList->addItem(f);
    }
    if (!files.isEmpty())
        SettingsService::setLastDirectory(QStringLiteral("convert"), QFileInfo(files.first()).absolutePath());
    emit inputsChanged();
}

void ConvertPanel::onAddDirectory()
{
    const QString startDir = SettingsService::lastDirectory(QStringLiteral("convert"));
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Select Directory"), startDir);
    if (dir.isEmpty())
        return;

    QDirIterator it(dir, m_dirFilters, QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext())
    {
        const QString f = it.next();
        if (m_fileList->findItems(f, Qt::MatchExactly).isEmpty())
            m_fileList->addItem(f);
    }
    SettingsService::setLastDirectory(QStringLiteral("convert"), dir);
    emit inputsChanged();
}

void ConvertPanel::onRemoveSelected()
{
    qDeleteAll(m_fileList->selectedItems());
    emit inputsChanged();
}

void ConvertPanel::onClear()
{
    m_fileList->clear();
    emit inputsChanged();
}

void ConvertPanel::onBrowseOutputDir()
{
    const QString startDir = outputDir().isEmpty()
                                 ? SettingsService::lastDirectory(QStringLiteral("convert"))
                                 : outputDir();
    const QString dir = QFileDialog::getExistingDirectory(this, tr("Select Output Directory"), startDir);
    if (!dir.isEmpty())
        m_outputDirEdit->setText(dir);
}

// ============================================================
//                     BatchConvertDialog
// ============================================================

namespace {

QList<QPair<QString, QString>> buildModelFormats()
{
    QList<QPair<QString, QString>> out;
    for (const QString& fmt : ModelConverter::getOSGExportFormats())
        out << qMakePair(QStringLiteral("%1 (.%2)").arg(fmt.toUpper(), fmt), fmt);
    for (const QString& fmt : ModelConverter::getAssimpExportFormats())
    {
        if (!ModelConverter::isOSGExportFormat(fmt))
            out << qMakePair(QStringLiteral("%1 (.%2)").arg(fmt.toUpper(), fmt), fmt);
    }
    return out;
}

QList<QPair<QString, QString>> buildImageFormats()
{
    QList<QPair<QString, QString>> out;
    for (const QString& fmt : ImageConverter::getExportFormats())
        out << qMakePair(QStringLiteral("%1 (.%2)").arg(fmt.toUpper(), fmt), fmt);
    return out;
}

QList<QPair<QString, QString>> buildVectorFormats()
{
    QList<QPair<QString, QString>> out;
    for (const auto& f : VectorConverter::getExportFormats())
        out << qMakePair(QStringLiteral("%1 (.%2)").arg(f.label, f.extension), f.extension);
    return out;
}

QList<QPair<QString, QString>> buildRasterFormats()
{
    QList<QPair<QString, QString>> out;
    for (const auto& f : RasterConverter::getExportFormats())
        out << qMakePair(QStringLiteral("%1 (.%2)").arg(f.label, f.extension), f.extension);
    return out;
}

QStringList globsFor(FileCategory category)
{
    return FormatRegistry::globPatterns(category);
}

} // namespace

BatchConvertDialog::BatchConvertDialog(QWidget* parent)
    : QDialog(parent)
{
    setupUI();

    connect(m_convertBtn, &QPushButton::clicked, this, &BatchConvertDialog::startConversion);
    connect(m_cancelBtn,  &QPushButton::clicked, this, &BatchConvertDialog::cancelConversion);
    connect(m_closeBtn,   &QPushButton::clicked, this, &QDialog::close);
}

BatchConvertDialog::~BatchConvertDialog()
{
    stopWorkerThread();
}

void BatchConvertDialog::setupUI()
{
    setWindowTitle(tr("Format Conversion"));
    resize(760, 580);

    QVBoxLayout* main = new QVBoxLayout(this);

    m_tabs = new QTabWidget;

    m_modelPanel  = new ConvertPanel(buildModelFormats(),
                                     ModelLoader::getSupportedFormatsFilter(),
                                     globsFor(FileCategory::Model));
    m_tabs->addTab(m_modelPanel, tr("Model"));

    m_imagePanel  = new ConvertPanel(buildImageFormats(),
                                     ImageConverter::getImportFormatsFilter(),
                                     globsFor(FileCategory::Image));
    m_tabs->addTab(m_imagePanel, tr("Image"));

    m_vectorPanel = new ConvertPanel(buildVectorFormats(),
                                     VectorConverter::getImportFormatsFilter(),
                                     globsFor(FileCategory::Vector));
    m_tabs->addTab(m_vectorPanel, tr("Vector"));

    m_rasterPanel = new ConvertPanel(buildRasterFormats(),
                                     RasterConverter::getImportFormatsFilter(),
                                     globsFor(FileCategory::Raster));
    m_tabs->addTab(m_rasterPanel, tr("Raster"));

    main->addWidget(m_tabs);

    QHBoxLayout* progressRow = new QHBoxLayout;
    m_progressBar = new QProgressBar;
    m_progressBar->setValue(0);
    m_statusLabel = new QLabel(tr("Ready"));
    progressRow->addWidget(m_progressBar, 1);
    progressRow->addWidget(m_statusLabel);
    main->addLayout(progressRow);

    QHBoxLayout* btnRow = new QHBoxLayout;
    btnRow->addStretch();
    m_convertBtn = new QPushButton(tr("Start Conversion"));
    m_convertBtn->setEnabled(false);
    m_cancelBtn = new QPushButton(tr("Cancel"));
    m_cancelBtn->setEnabled(false);
    m_closeBtn = new QPushButton(tr("Close"));
    btnRow->addWidget(m_convertBtn);
    btnRow->addWidget(m_cancelBtn);
    btnRow->addWidget(m_closeBtn);
    main->addLayout(btnRow);

    for (ConvertPanel* panel : { m_modelPanel, m_imagePanel, m_vectorPanel, m_rasterPanel })
        connect(panel, &ConvertPanel::inputsChanged, this, &BatchConvertDialog::updateConvertButton);

    connect(m_tabs, &QTabWidget::currentChanged, this, [this](int) { updateConvertButton(); });
}

ConvertPanel* BatchConvertDialog::currentPanel() const
{
    switch (m_tabs->currentIndex())
    {
    case TabModel:  return m_modelPanel;
    case TabImage:  return m_imagePanel;
    case TabVector: return m_vectorPanel;
    case TabRaster: return m_rasterPanel;
    default:        return nullptr;
    }
}

void BatchConvertDialog::updateConvertButton()
{
    if (m_converting)
    {
        m_convertBtn->setEnabled(false);
        return;
    }
    const ConvertPanel* panel = currentPanel();
    m_convertBtn->setEnabled(panel && panel->isReady());
}

void BatchConvertDialog::setBusy(bool busy)
{
    m_converting = busy;
    m_convertBtn->setEnabled(!busy);
    m_cancelBtn->setEnabled(busy);
    for (ConvertPanel* panel : { m_modelPanel, m_imagePanel, m_vectorPanel, m_rasterPanel })
        panel->setBusy(busy);
    if (!busy)
        updateConvertButton();
}

void BatchConvertDialog::startConversion()
{
    if (m_converting || m_thread)
        return;

    ConvertPanel* panel = currentPanel();
    if (!panel || !panel->isReady())
        return;

    ConvertTask task;
    task.files         = panel->files();
    task.outputFormat  = panel->currentFormatExt();
    task.outputDir     = panel->outputDir();
    task.overwriteExisting = true;

    switch (m_tabs->currentIndex())
    {
    case TabModel:  task.category = FileCategory::Model;  break;
    case TabImage:  task.category = FileCategory::Image;  break;
    case TabVector: task.category = FileCategory::Vector; break;
    case TabRaster: task.category = FileCategory::Raster; break;
    default: return;
    }

    SettingsService::setLastDirectory(QStringLiteral("convert"), task.outputDir);

    m_progressBar->setMaximum(task.files.size());
    m_progressBar->setValue(0);
    m_statusLabel->setText(tr("Preparing..."));
    setBusy(true);

    m_thread = new QThread(this);
    m_worker = new ConvertWorker;
    m_worker->moveToThread(m_thread);

    connect(m_thread, &QThread::finished, m_worker, &QObject::deleteLater);
    connect(m_worker, &ConvertWorker::progress, this, &BatchConvertDialog::onWorkerProgress);
    connect(m_worker, &ConvertWorker::finished, this, &BatchConvertDialog::onWorkerFinished);

    // 任务按值捕获，避免对话框关闭后访问已释放的 UI 状态
    ConvertWorker* worker = m_worker;
    connect(m_thread, &QThread::started, m_worker, [worker, task]() { worker->run(task); });

    m_thread->start();
}

void BatchConvertDialog::cancelConversion()
{
    if (!m_worker)
        return;

    m_worker->cancel();
    m_cancelBtn->setEnabled(false);
    m_statusLabel->setText(tr("Cancelling..."));
}

void BatchConvertDialog::onWorkerProgress(int current, int total, const QString& fileName)
{
    if (total > 0)
    {
        m_progressBar->setMaximum(total);
        m_progressBar->setValue(current);
    }
    m_statusLabel->setText(tr("Converting %1/%2: %3").arg(current).arg(total).arg(fileName));
}

void BatchConvertDialog::onWorkerFinished(int okCount, int failCount, const QStringList& failures)
{
    m_progressBar->setValue(m_progressBar->maximum());

    stopWorkerThread();
    setBusy(false);

    const QString summary = tr("Conversion finished: %1 succeeded, %2 failed.").arg(okCount).arg(failCount);
    m_statusLabel->setText(summary);

    if (failCount == 0)
    {
        QMessageBox::information(this, tr("Conversion Complete"), summary);
        return;
    }

    QString details = summary;
    const int shown = qMin(failures.size(), 15);
    for (int i = 0; i < shown; ++i)
        details += QLatin1Char('\n') + failures.at(i);
    if (failures.size() > shown)
        details += QLatin1Char('\n') + tr("... and %1 more").arg(failures.size() - shown);

    QMessageBox::warning(this, tr("Conversion Finished"), details);
}

void BatchConvertDialog::stopWorkerThread()
{
    if (m_worker)
    {
        m_worker->cancel();
        m_worker = nullptr;   // deleteLater 由线程 finished 信号负责
    }
    if (m_thread)
    {
        m_thread->quit();
        m_thread->wait();
        m_thread->deleteLater();
        m_thread = nullptr;
    }
}

void BatchConvertDialog::closeEvent(QCloseEvent* event)
{
    if (m_converting)
    {
        const auto answer = QMessageBox::question(this, tr("Conversion in Progress"),
                                                  tr("A conversion is still running. Cancel it and close?"),
                                                  QMessageBox::Yes | QMessageBox::No,
                                                  QMessageBox::No);
        if (answer != QMessageBox::Yes)
        {
            event->ignore();
            return;
        }
        setBusy(false);
    }

    stopWorkerThread();
    QDialog::closeEvent(event);
}

void BatchConvertDialog::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::LanguageChange)
        retranslateUI();
    QDialog::changeEvent(event);
}

void BatchConvertDialog::retranslateUI()
{
    setWindowTitle(tr("Format Conversion"));
    if (m_tabs)
    {
        m_tabs->setTabText(TabModel,  tr("Model"));
        m_tabs->setTabText(TabImage,  tr("Image"));
        m_tabs->setTabText(TabVector, tr("Vector"));
        m_tabs->setTabText(TabRaster, tr("Raster"));
    }
    m_convertBtn->setText(tr("Start Conversion"));
    m_cancelBtn->setText(tr("Cancel"));
    m_closeBtn->setText(tr("Close"));

    for (ConvertPanel* panel : { m_modelPanel, m_imagePanel, m_vectorPanel, m_rasterPanel })
    {
        if (panel)
            panel->retranslateUI();
    }
}
