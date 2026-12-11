// 查看器控件测试：材质预览球、图片查看器与矢量查看器。
//
// 由 tst_features.cpp 按模块拆分而来：公共夹具见 FeatureTestBase.h，
// 事件注入与几何构造工具见 FeatureTestSupport.h。
#include "FeatureTestBase.h"

class ViewerFeatureTest : public FeatureTestBase
{
    Q_OBJECT

private slots:
    void initTestCase() { initFixture(); }
    void cleanupTestCase() { cleanupFixture(); }

    void materialPreviewWidget();
    void imageViewerWidget();
    void vectorViewerWidget();
};

void ViewerFeatureTest::materialPreviewWidget()
{
    MaterialPreviewWidget preview;
    preview.resize(180, 180);
    preview.move(60, 60);
    preview.show();
    QVERIFY(QTest::qWaitForWindowExposed(&preview, 5000));
    QTest::qWait(150);

    preview.setDiffuseColor(QColor(220, 60, 60));
    preview.setSpecularColor(Qt::white);
    preview.setShininess(96.0f);
    preview.setOpacity(0.85f);
    preview.setTwoSided(true);
    preview.setEmissiveColor(QColor(0, 0, 120), 0.5f);
    QTest::qWait(150);

    const QImage img = preview.grabFramebuffer();
    QVERIFY(!img.isNull());
    QVERIFY(img.width() >= 150);

    // 中心区域应当有球体像素（与四角背景色不同）
    const QRgb bg = img.pixel(2, 2);
    QVERIFY2(nonBackgroundPixels(img, bg, 12) > 200,
             "预览球没有绘制出可见球体");

    // --- 颜色必须真实反映到球体上（回归：GL_COLOR_MATERIAL 会把球体固定为白色）
    preview.setEmissiveColor(Qt::black, 0.0f);
    preview.setSpecularColor(Qt::black);
    preview.setOpacity(1.0f);
    preview.setTwoSided(false);
    preview.setDiffuseColor(QColor(230, 40, 40));
    QTest::qWait(150);
    const QImage redImg = preview.grabFramebuffer();
    QVERIFY(!redImg.isNull());
    const QRgb redCenter = redImg.pixel(redImg.width() / 2, redImg.height() / 2);
    QVERIFY2(qRed(redCenter) > qGreen(redCenter) + 20 &&
                 qRed(redCenter) > qBlue(redCenter) + 20,
             qPrintable(QStringLiteral("预览球未反映红色漫反射：center=(%1,%2,%3)")
                            .arg(qRed(redCenter)).arg(qGreen(redCenter)).arg(qBlue(redCenter))));

    preview.setDiffuseColor(QColor(30, 60, 220));
    QTest::qWait(150);
    const QImage blueImg = preview.grabFramebuffer();
    QVERIFY(!blueImg.isNull());
    const QRgb blueCenter = blueImg.pixel(blueImg.width() / 2, blueImg.height() / 2);
    QVERIFY2(qBlue(blueCenter) > qRed(blueCenter) + 20,
             qPrintable(QStringLiteral("切换蓝色后预览球未变化：center=(%1,%2,%3)")
                            .arg(qRed(blueCenter)).arg(qGreen(blueCenter)).arg(qBlue(blueCenter))));
}

void ViewerFeatureTest::imageViewerWidget()
{
    // 生成一张渐变 PNG 作为输入
    QImage source(64, 48, QImage::Format_RGB32);
    for (int y = 0; y < source.height(); ++y)
        for (int x = 0; x < source.width(); ++x)
            source.setPixel(x, y, qRgb(x * 4, y * 5, 128));
    const QString png = QDir(m_tmp.path()).filePath(QStringLiteral("viewer_input.png"));
    QVERIFY(source.save(png));

    osg::ref_ptr<osg::Image> image = osgDB::readImageFile(png.toStdString());
    QVERIFY(image.valid());

    ImageViewerWidget viewer;
    viewer.resize(360, 280);
    viewer.move(80, 80);
    viewer.show();
    QVERIFY(QTest::qWaitForWindowExposed(&viewer, 5000));
    viewer.loadImage(image.get(), png);
    QCOMPARE(viewer.imageWidth(), 64);
    QCOMPARE(viewer.imageHeight(), 48);

    QTest::qWait(200);
    const QImage frame = viewer.grabFramebuffer();
    QVERIFY(!frame.isNull());
    QVERIFY(frame.width() >= 300);

    viewer.clearImage();
    QCOMPARE(viewer.imageWidth(), 0);
}

void ViewerFeatureTest::vectorViewerWidget()
{
    GdalVectorData data;
    data.filePath = QStringLiteral("memory://test");
    data.format = QStringLiteral("Memory");
    data.geomType = QStringLiteral("Polygon");
    data.featureCount = 1;
    data.displayedCount = 1;
    data.layerCount = 1;
    data.minX = 0; data.minY = 0; data.maxX = 10; data.maxY = 10;

    GdalFeature feature;
    QPolygonF ring;
    ring << QPointF(1, 1) << QPointF(9, 1) << QPointF(9, 9) << QPointF(1, 9) << QPointF(1, 1);
    feature.rings.append(ring);
    feature.fid = 0;
    feature.geometryType = QStringLiteral("Polygon");
    data.features.append(feature);

    VectorViewerWidget viewer;
    viewer.resize(400, 320);
    viewer.move(100, 100);
    viewer.show();
    QVERIFY(QTest::qWaitForWindowExposed(&viewer, 5000));
    viewer.loadData(&data);
    QTest::qWait(150);

    const QImage shot = viewer.grab().toImage();
    QVERIFY(!shot.isNull());
    QVERIFY2(nonBackgroundPixels(shot, shot.pixel(2, 2), 10) > 100,
             "矢量多边形未绘制");

    int hoverCount = 0;
    connect(&viewer, &VectorViewerWidget::featureHovered, this,
            [&](int) { ++hoverCount; });
    const QPoint vcenter(viewer.width() / 2, viewer.height() / 2);
    QVERIFY2(hoverUntil(&viewer, vcenter, [&] { return hoverCount > 0; }),
             "矢量要素悬停未上报");

    viewer.clearData();
}

int main(int argc, char** argv)
{
    return runFeatureTests<ViewerFeatureTest>(argc, argv);
}

#include "tst_viewers.moc"

