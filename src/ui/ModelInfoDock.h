#pragma once

#include <QDockWidget>
#include <QTreeWidget>

#include <functional>

#include "loader/ModelLoader.h"
#include "loader/GdalRasterLoader.h"
#include "core/GdalVectorData.h"

#include <osg/Node>
#include <osg/Image>

// General-purpose info dock.
// Default content is empty; populated based on the currently loaded asset type:
//   - 3D model        : updateInfo(ModelInfo) + updateNodeInfo(selected node)
//   - Image / Raster  : showImageInfo(...) / showRasterInfo(...)
//   - Vector dataset  : showVectorInfo(...) + showVectorFeatureInfo(selected feature)
class ModelInfoDock : public QDockWidget
{
    Q_OBJECT

public:
    explicit ModelInfoDock(QWidget* parent = nullptr);

    // Common
    void clearInfo();

    // 3D model
    void updateInfo(const ModelInfo& info);
    void updateNodeInfo(osg::Node* node);

    // 2D image / GDAL raster
    void showImageInfo(const QString& filePath, const osg::Image* image);
    void showRasterInfo(const QString& filePath, const GdalRasterMeta& meta, const osg::Image* image);

    // GDAL vector
    void showVectorInfo(const GdalVectorData& data);
    void showVectorFeatureInfo(const GdalFeature& feat);

protected:
    void changeEvent(QEvent* event) override;

private:
    void setupUI();
    void retranslateUI();

    // 向量信息摘要：showVectorInfo() 入参含全部要素数据，语言切换时只需用
    // 摘要按新语言重绘，避免复制可能很大的 features 列表
    struct VectorSummary
    {
        QString filePath, format, crs, geomType;
        int featureCount = 0, displayedCount = 0, layerCount = 0;
        bool truncated = false;
        double minX = 0, minY = 0, maxX = 0, maxY = 0;
    };
    void showVectorSummary(const VectorSummary& summary);

    // Helpers
    QTreeWidgetItem* addGroup(const QString& title);
    void addKV(QTreeWidgetItem* group, const QString& key, const QString& value);
    static QString formatBytes(qint64 bytes);
    static QString pixelFormatName(unsigned int glFormat);
    void collectNodeStats(const osg::Node* node, unsigned int& vertexCount, unsigned int& faceCount, unsigned int& drawableCount);

    // Replace the appended "selection" group (e.g. selected node / selected feature).
    void clearSelectionGroup();

    QTreeWidget* m_treeWidget = nullptr;

    // Tail group for selection (Selected Node / Selected Feature). Owned by m_treeWidget.
    QTreeWidgetItem* m_selectionGroup = nullptr;

    // 按当前语言重绘当前内容：所有树内文本（分组名/字段名）都是建树时写入的
    // tr() 结果，语言切换后只能整棵树重建，因此记录最近一次的填充方式
    std::function<void()> m_rebuild;
};
