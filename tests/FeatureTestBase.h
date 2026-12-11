// 功能测试公共夹具：临时目录、可加载的立方体模型、模态框自动关闭。
// 派生用例在 initTestCase/cleanupTestCase 里调用 initFixture/cleanupFixture，
// 其余断言与场景构造继续使用 FeatureTestSupport.h 里的工具。
#pragma once

#include "FeatureTestSupport.h"

class FeatureTestBase : public QObject
{
public:
    explicit FeatureTestBase(QObject* parent = nullptr) : QObject(parent) {}

protected:
    void initFixture()
    {
        Logger::init(QDir::tempPath() + QStringLiteral("/modelviewer_feature_test_logs"));
        ensureGdalRegistered();

        if (!m_tmp.isValid())
        {
            QFAIL("cannot create a temporary directory for the fixture model");
            return;
        }

        osg::ref_ptr<osg::Group> root = new osg::Group;
        root->addChild(makeCubeGeode(true));
        m_cubeFile = QDir(m_tmp.path()).filePath(QStringLiteral("feature_cube.osgb"));
        if (!osgDB::writeNodeFile(*root, m_cubeFile.toStdString()) ||
            QFileInfo(m_cubeFile).size() <= 0)
        {
            QFAIL("cannot write the fixture cube model");
            return;
        }

        m_modalCloser = std::make_unique<ModalCloser>();
    }

    void cleanupFixture()
    {
        m_modalCloser.reset();
        Logger::shutdown();
    }

    QTemporaryDir m_tmp;
    QString m_cubeFile;
    std::unique_ptr<ModalCloser> m_modalCloser;
};
