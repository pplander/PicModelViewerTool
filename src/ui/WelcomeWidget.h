#pragma once

#include <QWidget>
#include <QColor>
#include <QVBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QList>

class QScrollArea;
class QFrame;
class QDragEnterEvent;
class QDragMoveEvent;
class QDragLeaveEvent;
class QDropEvent;
class QResizeEvent;

class WelcomeWidget : public QWidget
{
    Q_OBJECT

public:
    explicit WelcomeWidget(QWidget* parent = nullptr);

    void retranslateUI();
    // 品牌图标按当前主题强调色重绘制（切换主题时由 MainWindow 调用）
    void setThemeAccent(const QColor& accent);

signals:
    void openClicked();
    void convertClicked();
    void recentFileClicked(const QString& filePath);
    // 文件被拖入欢迎页并松开：交给 MainWindow 按格式统一分发加载
    void fileDropped(const QString& filePath);

public slots:
    void setRecentFiles(const QStringList& files);

protected:
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void setupUI();
    void setDropActive(bool active);
    void refreshBrandIcon();

    QColor m_accent = QColor(QStringLiteral("#5b9dff"));

    QLabel* m_iconLabel = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_subtitleLabel = nullptr;

    // 入口卡片：主操作 + 次要操作
    QPushButton* m_openButton = nullptr;
    QPushButton* m_convertButton = nullptr;
    QLabel* m_openHint = nullptr;
    QLabel* m_convertHint = nullptr;

    // 最近文件（列表放进滚动区，避免条目过多撑破页面）
    QWidget* m_recentPanel = nullptr;
    QScrollArea* m_recentScroll = nullptr;
    QVBoxLayout* m_recentLayout = nullptr;
    QLabel* m_recentTitleLabel = nullptr;
    QLabel* m_recentEmptyLabel = nullptr;

    QLabel* m_tipLabel = nullptr;

    // 拖拽进行中的覆盖提示（松开即打开），避免用户不知道可以松手
    QFrame* m_dropOverlay = nullptr;
    QLabel* m_dropHintLabel = nullptr;
    QLabel* m_dropSubLabel = nullptr;
    bool    m_dropActive = false;
};
