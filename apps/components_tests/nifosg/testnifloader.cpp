#include "../nif/node.hpp"

#include <components/nif/controller.hpp>
#include <components/nif/data.hpp>
#include <components/nif/node.hpp>
#include <components/nif/particle.hpp>
#include <components/nif/property.hpp>
#include <components/nifosg/nifloader.hpp>
#include <components/resource/bgsmfilemanager.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/sceneutil/visitor.hpp>
#include <components/vfs/manager.hpp>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <osg/Depth>
#include <osg/Group>
#include <osg/ValueObject>
#include <osgParticle/ParticleSystem>

#include <array>
#include <limits>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace
{
    using namespace testing;
    using namespace NifOsg;
    using namespace Nif::Testing;

    constexpr VFS::Path::NormalizedView testNif("test.nif");

    struct BaseNifOsgLoaderTest
    {
        VFS::Manager mVfs;
        Resource::ImageManager mImageManager{ &mVfs, 0 };
        Resource::BgsmFileManager mMaterialManager{ &mVfs, 0 };
        void checkNode(const osg::Node& root, std::string_view prefix = {}, bool lighting = false) const
        {
            ASSERT_NE(root.asGroup(), nullptr);
            EXPECT_EQ(root.getDataVariance(), osg::Object::STATIC);
            std::string hash;
            ASSERT_TRUE(root.getUserValue("fileHash", hash));
            EXPECT_TRUE(hash.empty());
            ASSERT_EQ(root.asGroup()->getNumChildren(), 1u);
            const auto* child = root.asGroup()->getChild(0)->asGroup();
            ASSERT_NE(child, nullptr);
            EXPECT_EQ(child->getNumChildren(), 0u);
            EXPECT_EQ(child->getDataVariance(), osg::Object::STATIC);
            unsigned record = 0;
            ASSERT_TRUE(child->getUserValue("recordIndex", record));
            EXPECT_EQ(record, std::numeric_limits<unsigned>::max());
            const auto* state = child->getStateSet();
            if (prefix.empty())
            {
                EXPECT_EQ(state, nullptr);
                return;
            }
            std::string actual;
            ASSERT_TRUE(child->getUserValue("shaderPrefix", actual));
            EXPECT_EQ(actual, prefix);
            ASSERT_NE(state, nullptr);
            EXPECT_EQ(state->getModeList().size(), lighting ? 1u : 0u);
            EXPECT_EQ(state->getAttributeList().size(), lighting ? 1u : 0u);
            if (lighting)
            {
                EXPECT_EQ(state->getMode(GL_DEPTH_TEST), osg::StateAttribute::ON);
                const auto* depth = dynamic_cast<const osg::Depth*>(state->getAttribute(osg::StateAttribute::DEPTH));
                ASSERT_NE(depth, nullptr);
                EXPECT_EQ(depth->getFunction(), osg::Depth::LEQUAL);
            }
        }
    };

    struct NifOsgLoaderTest : Test, BaseNifOsgLoaderTest
    {
    };

    TEST_F(NifOsgLoaderTest, shouldLoadFileWithDefaultNode)
    {
        Nif::NiAVObject node;
        init(node);
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&node);
        auto result = Loader::load(file, &mImageManager, &mMaterialManager);
        ASSERT_TRUE(result);
        checkNode(*result);
    }

    struct ShaderPrefixParams
    {
        unsigned int mShaderType;
        std::string_view mExpectedShaderPrefix;
    };

    struct NifOsgLoaderBSShaderPrefixTest : TestWithParam<ShaderPrefixParams>, BaseNifOsgLoaderTest
    {
        static constexpr std::array sParams = {
            ShaderPrefixParams{ static_cast<unsigned int>(Nif::BSShaderType::ShaderType_Default), "bs/default" },
            ShaderPrefixParams{ static_cast<unsigned int>(Nif::BSShaderType::ShaderType_NoLighting), "bs/nolighting" },
            ShaderPrefixParams{ static_cast<unsigned int>(Nif::BSShaderType::ShaderType_Tile), "bs/default" },
            ShaderPrefixParams{ std::numeric_limits<unsigned int>::max(), "bs/default" },
        };
    };

    TEST_P(NifOsgLoaderBSShaderPrefixTest, shouldAddShaderPrefix)
    {
        Nif::NiAVObject node;
        init(node);
        Nif::BSShaderPPLightingProperty property;
        property.mRecordType = Nif::RC_BSShaderPPLightingProperty;
        property.mTextureSet = nullptr;
        property.mController = nullptr;
        property.mType = GetParam().mShaderType;
        node.mProperties.push_back(Nif::RecordPtrT<Nif::NiProperty>(&property));
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&node);
        auto result = Loader::load(file, &mImageManager, &mMaterialManager);
        ASSERT_TRUE(result);
        checkNode(*result, GetParam().mExpectedShaderPrefix);
    }

    INSTANTIATE_TEST_SUITE_P(Params, NifOsgLoaderBSShaderPrefixTest, ValuesIn(NifOsgLoaderBSShaderPrefixTest::sParams));

    struct NifOsgLoaderBSLightingShaderPrefixTest : TestWithParam<ShaderPrefixParams>, BaseNifOsgLoaderTest
    {
        static constexpr std::array sParams = {
            ShaderPrefixParams{
                static_cast<unsigned int>(Nif::BSLightingShaderType::ShaderType_Default), "bs/default" },
            ShaderPrefixParams{ static_cast<unsigned int>(Nif::BSLightingShaderType::ShaderType_Cloud), "bs/default" },
            ShaderPrefixParams{ std::numeric_limits<unsigned int>::max(), "bs/default" },
        };
    };

    TEST_P(NifOsgLoaderBSLightingShaderPrefixTest, shouldAddShaderPrefix)
    {
        Nif::NiAVObject node;
        init(node);
        Nif::BSLightingShaderProperty property;
        property.mRecordType = Nif::RC_BSLightingShaderProperty;
        property.mTextureSet = nullptr;
        property.mController = nullptr;
        property.mType = GetParam().mShaderType;
        property.mShaderFlags1 |= Nif::BSShaderFlags1::BSSFlag1_DepthTest;
        property.mShaderFlags2 |= Nif::BSShaderFlags2::BSSFlag2_DepthWrite;
        node.mProperties.push_back(Nif::RecordPtrT<Nif::NiProperty>(&property));
        Nif::NIFFile file(testNif);
        file.mRoots.push_back(&node);
        auto result = Loader::load(file, &mImageManager, &mMaterialManager);
        ASSERT_TRUE(result);
        checkNode(*result, GetParam().mExpectedShaderPrefix, true);
    }

    INSTANTIATE_TEST_SUITE_P(
        Params, NifOsgLoaderBSLightingShaderPrefixTest, ValuesIn(NifOsgLoaderBSLightingShaderPrefixTest::sParams));

    TEST_F(NifOsgLoaderTest, shouldApplyAgeAffectorsToSavedParticlesOnLoad)
    {
        Nif::NiColorData colorData;
        colorData.mKeyMap = std::make_shared<Nif::Vector4KeyMap>();
        colorData.mKeyMap->mInterpolationType = Nif::InterpolationType_Linear;
        colorData.mKeyMap->mKeys.push_back({ 0.f, { osg::Vec4f(1.f, 1.f, 1.f, 1.f), {}, {} } });
        colorData.mKeyMap->mKeys.push_back({ 1.f, { osg::Vec4f(0.2f, 0.2f, 0.2f, 0.f), {}, {} } });

        Nif::NiParticleColorModifier color;
        color.mRecordType = Nif::RC_NiParticleColorModifier;
        color.mNext = nullptr;
        color.mController = nullptr;
        color.mData = &colorData;

        Nif::NiParticleGrowFade growFade;
        growFade.mRecordType = Nif::RC_NiParticleGrowFade;
        growFade.mNext = &color;
        growFade.mController = nullptr;
        growFade.mGrowTime = 1.f;
        growFade.mFadeTime = 0.f;

        Nif::NiParticlesData data;
        data.mNumParticles = 2;
        data.mActiveCount = 2;
        data.mVertices = { osg::Vec3f(0.f, 0.f, 0.f), osg::Vec3f(10.f, 0.f, 0.f) };
        data.mBoundingSphere = { glm::vec3(0.f), 10.f };

        for (const bool emits : { true, false })
        {
            SCOPED_TRACE(emits ? "emits" : "emits nothing");

            Nif::NiNode root;
            init(root);
            root.mRecordType = Nif::RC_NiNode;
            root.mRecordIndex = 0;

            Nif::NiParticleSystemController controller{};
            init(controller);
            controller.mRecordType = Nif::RC_NiParticleSystemController;
            controller.mFlags = Nif::NiTimeController::Flag_Active;
            controller.mInitialColor = osg::Vec4f(1.f, 1.f, 1.f, 1.f);
            controller.mInitialSize = 4.f;
            controller.mEmitter = emits ? &root : nullptr;
            controller.mModifier = &growFade;
            controller.mCollider = nullptr;
            for (const float age : { 0.5f, 1.5f })
            {
                Nif::NiParticleInfo& info = controller.mParticles.emplace_back();
                info.mAge = age;
                info.mLifespan = 2.f;
                info.mCode = static_cast<uint16_t>(controller.mParticles.size() - 1);
            }

            Nif::NiParticles particles;
            init(particles);
            particles.mRecordType = Nif::RC_NiParticles;
            particles.mRecordIndex = 1;
            particles.mData = Nif::NiGeometryDataPtr(&data);
            particles.mController = &controller;
            root.mChildren.push_back(Nif::NiAVObjectPtr(&particles));

            Nif::NIFFile file(testNif);
            file.mRoots.push_back(&root);
            auto result = Loader::load(file, &mImageManager, &mMaterialManager);

            SceneUtil::FindByClassVisitor find("ParticleSystem");
            result->accept(find);
            ASSERT_EQ(find.mFoundNodes.size(), 1u);
            const auto& system = static_cast<const osgParticle::ParticleSystem&>(*find.mFoundNodes.front());
            ASSERT_EQ(system.numParticles(), 2);

            // Age 0.5 of 2: colour 1 - 0.8 * 0.25 = 0.8, alpha 0.75, size 4 * 0.5 / 1 = 2
            const osgParticle::Particle& young = *system.getParticle(0);
            EXPECT_FLOAT_EQ(young.getCurrentColor().r(), 0.8f);
            EXPECT_FLOAT_EQ(young.getCurrentAlpha(), 0.75f);
            EXPECT_FLOAT_EQ(young.getCurrentSize(), 2.f);

            // Age 1.5 of 2: colour 1 - 0.8 * 0.75 = 0.4, alpha 0.25, fully grown so size 4
            const osgParticle::Particle& old = *system.getParticle(1);
            EXPECT_FLOAT_EQ(old.getCurrentColor().r(), 0.4f);
            EXPECT_FLOAT_EQ(old.getCurrentAlpha(), 0.25f);
            EXPECT_FLOAT_EQ(old.getCurrentSize(), 4.f);
        }
    }
}
