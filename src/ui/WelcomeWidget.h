#pragma once

#include <QWidget>
#include <QVBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QList>

class QScrollArea;

class WelcomeWidget : public QWidget
{
    Q_OBJECT

public:
    explicit WelcomeWidget(QWidget* parent = nullptr);

    void retranslateUI();

signals:
    void openClicked();
    void convertClicked();
    void recentFileClicked(const QString& filePath);

public slots:
    void setRecentFiles(const QStringList& files);

private:
    void setupUI();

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
};
