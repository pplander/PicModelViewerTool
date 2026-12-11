#include "ui/WelcomeWidget.h"

#include "core/FormatRegistry.h"
#include "ui/ThemeIcons.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QFont>
#include <QFile>
#include <QFrame>
#include <QScrollArea>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QMimeData>
#include <QResizeEvent>
#include <QUrl>

namespace {

// 从拖拽数据里取第一个真正能打开的本地文件：文件夹、快捷方式与不支持的
// 扩展名一律跳过，避免松手后把无效路径交给加载器弹出错误对话框。
QString firstSupportedLocalFile(const QMimeData* mimeData)
{
    if (!mimeData || !mimeData->hasUrls())
        return QString();

    const QList<QUrl> urls = mimeData->urls();
    for (const QUrl& url : urls)
    {
        if (!url.isLocalFile())
            continue;
        const QString path = url.toLocalFile();
        if (!QFileInfo(path).isFile())
            continue;
        if (!FormatRegistry::isSupported(path))
            continue;
        return path;
    }
    return QString();
}

} // namespace

WelcomeWidget::WelcomeWidget(QWidget* parent)
    : QWidget(parent)
{
    // QWidget 子类默认不绘制 QSS 背景：显式开启样式化背景，
    // 否则主题里的径向渐变不生效、整页露出底层的黑色。
    setAttribute(Qt::WA_StyledBackground, true);
    setupUI();
}

void WelcomeWidget::setupUI()
{
    // 不包外层滚动区：布局按可用高度拉伸/收缩，最近文件面板占弹性空间，
    // 底部快捷键提示固定可见。
    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(40, 28, 40, 22);
    mainLayout->setSpacing(0);

    mainLayout->addStretch(1);

    // ---- 品牌区：图标 + 标题 + 副标题 ----
    m_iconLabel = new QLabel;
    m_iconLabel->setAlignment(Qt::AlignCenter);
    m_iconLabel->setObjectName("welcomeIcon");
    refreshBrandIcon();
    mainLayout->addWidget(m_iconLabel);

    mainLayout->addSpacing(12);

    m_titleLabel = new QLabel(tr("PicModelViewer"));
    m_titleLabel->setAlignment(Qt::AlignCenter);
    m_titleLabel->setObjectName("welcomeTitle");
    mainLayout->addWidget(m_titleLabel);

    mainLayout->addSpacing(6);

    m_subtitleLabel = new QLabel(tr("Browse 3D models, images and vector data in one place"));
    m_subtitleLabel->setAlignment(Qt::AlignCenter);
    m_subtitleLabel->setObjectName("welcomeSubtitle");
    mainLayout->addWidget(m_subtitleLabel);

    mainLayout->addSpacing(14);

    // ---- 入口卡片：打开文件（主） / 格式转换（次） ----
    QHBoxLayout* cardLayout = new QHBoxLayout;
    cardLayout->setSpacing(20);
    cardLayout->setAlignment(Qt::AlignCenter);

    // 入口按钮不附带主题无关的固定色图标（SVG stroke 无法随 QSS 着色，
    // 在浅色 accent 底上会失去对比度），改用纯文字强调 + 副标题说明。
    auto buildCard = [this, cardLayout](QPushButton*& button, QLabel*& hint,
                            const QString& objectName,
                            const QString& text, const QString& hintText) {
        QVBoxLayout* column = new QVBoxLayout;
        column->setSpacing(8);

        button = new QPushButton;
        button->setObjectName(objectName);
        button->setText(text);
        button->setCursor(Qt::PointingHandCursor);
        button->setMinimumSize(240, 46);
        column->addWidget(button, 0, Qt::AlignHCenter);

        hint = new QLabel(hintText);
        hint->setObjectName("welcomeCardHint");
        hint->setAlignment(Qt::AlignCenter);
        column->addWidget(hint);

        cardLayout->addLayout(column);
    };

    buildCard(m_openButton, m_openHint,
              "welcomeOpenButton",
              tr("Open File"), tr("Models / Images / Vectors / Rasters"));
    buildCard(m_convertButton, m_convertHint,
              "welcomeConvertButton",
              tr("Format Conversion"), tr("Convert between formats in batch"));

    connect(m_openButton, &QPushButton::clicked, this, &WelcomeWidget::openClicked);
    connect(m_convertButton, &QPushButton::clicked, this, &WelcomeWidget::convertClicked);

    mainLayout->addLayout(cardLayout);

    mainLayout->addSpacing(14);

    // ---- 最近文件：卡片式面板 + 内部滚动 ----
    m_recentPanel = new QFrame;
    m_recentPanel->setObjectName("recentPanel");
    // 兼顾最小宽度（避免面板塌陷、滚动条压住文件名）与最大宽度（防止过宽）
    m_recentPanel->setMinimumWidth(520);
    m_recentPanel->setMaximumWidth(620);
    m_recentPanel->setMaximumHeight(360);

    QVBoxLayout* panelLayout = new QVBoxLayout(m_recentPanel);
    panelLayout->setContentsMargins(20, 12, 20, 14);
    panelLayout->setSpacing(10);

    m_recentTitleLabel = new QLabel(tr("Recent Files"));
    m_recentTitleLabel->setObjectName("recentTitle");
    panelLayout->addWidget(m_recentTitleLabel);

    m_recentScroll = new QScrollArea;
    m_recentScroll->setObjectName("recentScroll");
    m_recentScroll->setWidgetResizable(true);
    m_recentScroll->setFrameShape(QFrame::NoFrame);
    m_recentScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_recentScroll->setMinimumHeight(96);

    QWidget* recentContent = new QWidget;
    recentContent->setObjectName("recentContent");
    m_recentLayout = new QVBoxLayout(recentContent);
    m_recentLayout->setContentsMargins(0, 0, 0, 0);
    m_recentLayout->setSpacing(2);
    m_recentLayout->addStretch(1);

    m_recentEmptyLabel = new QLabel(tr("No recent files yet"));
    m_recentEmptyLabel->setObjectName("recentEmpty");
    m_recentLayout->insertWidget(0, m_recentEmptyLabel);

    m_recentScroll->setWidget(recentContent);
    panelLayout->addWidget(m_recentScroll);

    // 最近文件面板占据弹性空间：窗口变高列表变长，窗口变矮自动收缩，
    // 底部提示行始终固定可见。
    QHBoxLayout* recentRow = new QHBoxLayout;
    recentRow->setSpacing(0);
    recentRow->addStretch(1);
    recentRow->addWidget(m_recentPanel, 2);
    recentRow->addStretch(1);
    mainLayout->addLayout(recentRow, 3);

    mainLayout->addSpacing(12);

    // ---- 底部快捷键提示 ----
    m_tipLabel = new QLabel(tr("Ctrl+O to open  ·  Drag files into the window  ·  Home to reset view"));
    m_tipLabel->setAlignment(Qt::AlignCenter);
    m_tipLabel->setObjectName("welcomeTip");
    mainLayout->addWidget(m_tipLabel);

    setAcceptDrops(true);

    // 拖拽覆盖提示：覆盖在整页之上，透明鼠标事件避免改变拖放目标判定。
    // 欢迎页自己 acceptDrops(true) 后必须处理拖放事件，否则 Qt 不会把
    // 事件继续传给 MainWindow，拖到启动页会毫无反应。
    m_dropOverlay = new QFrame(this);
    m_dropOverlay->setAttribute(Qt::WA_StyledBackground, true);
    m_dropOverlay->setObjectName(QStringLiteral("dropOverlay"));
    m_dropOverlay->setAttribute(Qt::WA_TransparentForMouseEvents);

    QVBoxLayout* overlayLayout = new QVBoxLayout(m_dropOverlay);
    overlayLayout->setContentsMargins(24, 24, 24, 24);
    overlayLayout->setSpacing(8);
    overlayLayout->addStretch(1);

    m_dropHintLabel = new QLabel(tr("Release to open the file"), m_dropOverlay);
    m_dropHintLabel->setAlignment(Qt::AlignCenter);
    QFont hintFont = m_dropHintLabel->font();
    hintFont.setPointSizeF(hintFont.pointSizeF() + 6.0);
    hintFont.setBold(true);
    m_dropHintLabel->setFont(hintFont);
    overlayLayout->addWidget(m_dropHintLabel);

    m_dropSubLabel = new QLabel(tr("Models / Images / Vectors / Rasters"), m_dropOverlay);
    m_dropSubLabel->setAlignment(Qt::AlignCenter);
    overlayLayout->addWidget(m_dropSubLabel);

    overlayLayout->addStretch(1);
    m_dropOverlay->hide();
}

void WelcomeWidget::setRecentFiles(const QStringList& files)
{
    if (!m_recentLayout)
        return;

    // 清空除末尾 stretch 之外的所有条目
    for (int i = m_recentLayout->count() - 1; i >= 0; --i)
    {
        QLayoutItem* item = m_recentLayout->itemAt(i);
        if (!item || item->spacerItem())
            continue;
        m_recentLayout->takeAt(i);
        if (QWidget* w = item->widget())
            w->deleteLater();
        delete item;
    }

    m_recentEmptyLabel = nullptr;

    if (files.isEmpty())
    {
        m_recentEmptyLabel = new QLabel(tr("No recent files yet"));
        m_recentEmptyLabel->setObjectName("recentEmpty");
        m_recentLayout->insertWidget(0, m_recentEmptyLabel);
        return;
    }

    // 展示全部最近文件（与“文件 → 最近文件”菜单保持一致），
    // 超出面板高度时由内部滚动区承接，不再撑破欢迎页布局。
    for (int i = 0; i < files.size(); ++i)
    {
        const QString& filePath = files[i];
        QPushButton* btn = new QPushButton(QFileInfo(filePath).fileName());
        btn->setObjectName("recentFileButton");
        btn->setIcon(ThemeIcons::icon(QStringLiteral(":/icons/open.svg")));
        btn->setIconSize(QSize(16, 16));
        btn->setCursor(Qt::PointingHandCursor);
        btn->setToolTip(filePath);
        connect(btn, &QPushButton::clicked, this, [this, filePath]() {
            emit recentFileClicked(filePath);
        });
        m_recentLayout->insertWidget(i, btn);
    }
}

void WelcomeWidget::setThemeAccent(const QColor& accent)
{
    if (!accent.isValid() || accent == m_accent)
        return;
    m_accent = accent;
    refreshBrandIcon();
}

void WelcomeWidget::refreshBrandIcon()
{
    if (!m_iconLabel)
        return;
    const QPixmap pixmap = ThemeIcons::pixmap(QStringLiteral(":/icons/welcome-model.svg"), 64, m_accent);
    if (!pixmap.isNull())
        m_iconLabel->setPixmap(pixmap);
}

void WelcomeWidget::retranslateUI()
{
    m_titleLabel->setText(tr("PicModelViewer"));
    m_subtitleLabel->setText(tr("Browse 3D models, images and vector data in one place"));
    m_openButton->setText(tr("Open File"));
    m_openHint->setText(tr("Models / Images / Vectors / Rasters"));
    m_convertButton->setText(tr("Format Conversion"));
    m_convertHint->setText(tr("Convert between formats in batch"));
    m_recentTitleLabel->setText(tr("Recent Files"));
    if (m_recentEmptyLabel)
        m_recentEmptyLabel->setText(tr("No recent files yet"));
    m_tipLabel->setText(tr("Ctrl+O to open  ·  Drag files into the window  ·  Home to reset view"));
    if (m_dropHintLabel)
        m_dropHintLabel->setText(tr("Release to open the file"));
    if (m_dropSubLabel)
        m_dropSubLabel->setText(tr("Models / Images / Vectors / Rasters"));
}

void WelcomeWidget::dragEnterEvent(QDragEnterEvent* event)
{
    if (firstSupportedLocalFile(event->mimeData()).isEmpty())
        return;   // 未接受：光标显示禁止，不会误触发加载

    event->acceptProposedAction();
    setDropActive(true);
}

void WelcomeWidget::dragMoveEvent(QDragMoveEvent* event)
{
    if (firstSupportedLocalFile(event->mimeData()).isEmpty())
        return;

    event->acceptProposedAction();
}

void WelcomeWidget::dragLeaveEvent(QDragLeaveEvent* event)
{
    Q_UNUSED(event);
    setDropActive(false);
}

void WelcomeWidget::dropEvent(QDropEvent* event)
{
    setDropActive(false);

    const QString filePath = firstSupportedLocalFile(event->mimeData());
    if (filePath.isEmpty())
        return;

    event->acceptProposedAction();
    emit fileDropped(filePath);
}

void WelcomeWidget::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    if (m_dropOverlay)
        m_dropOverlay->setGeometry(rect());
}

void WelcomeWidget::setDropActive(bool active)
{
    if (m_dropActive == active)
        return;

    m_dropActive = active;
    if (!m_dropOverlay)
        return;

    m_dropOverlay->setGeometry(rect());
    m_dropOverlay->setVisible(active);
    if (active)
        m_dropOverlay->raise();
}
