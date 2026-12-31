#include <apps/numidium/mwrender/animblendcontroller.hpp>
#include <apps/numidium/mwrender/rotatecontroller.hpp>
#include <components/esm4/loadland.hpp>
#include <components/esm4/loadltex.hpp>
#include <components/esm4/loadregn.hpp>
#include <components/esm4/soundparams.hpp>
#include <components/esmterrain/storage.hpp>
#include <components/misc/vector.hpp>
#include <components/nif/animation.hpp>
#include <components/nif/data.hpp>
#include <components/nif/facegen.hpp>
#include <components/nif/materialrules.hpp>
#include <components/resource/scenemodel.hpp>
#include <components/sceneutil/actorbindings.hpp>
#include <components/sceneutil/controllersource.hpp>
#include <sstream>

#include <iostream>
#include <stdexcept>

namespace
{
    void check(bool condition, const char* message)
    {
        if (!condition)
            throw std::runtime_error(message);
    }

    Nif::NiKeyframeData track()
    {
        Nif::NiKeyframeData data;
        data.mTranslations = std::make_shared<Nif::Vector3KeyMap>();
        data.mTranslations->mInterpolationType = Nif::InterpolationType_Linear;
        data.mTranslations->mKeys = { { 0.f, { Misc::Vec3f(), {}, {} } }, { 1.f, { Misc::Vec3f(4, 6, 8), {}, {} } } };
        return data;
    }

    struct TerrainFixture : ESMTerrain::Storage
    {
        ESM4::Land mLand{};
        ESM4::LandTexture mTexture{};
        std::shared_ptr<ESMTerrain::LandObject> mCell;
        TerrainFixture()
            : Storage(nullptr)
        {
            mLand.mDefaultDiffuseMap = VFS::Path::NormalizedView("fallback.dds");
            mTexture.mTextureFile = "rock.dds";
        }
        std::shared_ptr<const ESMTerrain::LandObject> getLand(ESM::ExteriorCellLocation) override { return mCell; }
        const VFS::Path::Normalized* getLandTexture(std::uint16_t, int) override { return nullptr; }
        const ESM4::LandTexture* getEsm4LandTexture(ESM::RefId id) const override
        {
            return id == ESM::RefId(ESM::FormId{ 1, 0 }) ? &mTexture : nullptr;
        }
        const ESM4::TextureSet* getEsm4TextureSet(ESM::RefId) const override { return nullptr; }
        Bgsm::MaterialFilePtr getEsm4Material(VFS::Path::NormalizedView) const override { return {}; }
        void getBounds(float&, float&, float&, float&, ESM::RefId) override {}
    };

    void checkTerrain()
    {
        TerrainFixture terrain;
        Terrain::Storage::ImageVector maps;
        std::vector<Terrain::LayerInfo> layers;
        const auto sample = [&] {
            terrain.mCell = std::make_shared<ESMTerrain::LandObject>(terrain.mLand, 0);
            maps.clear();
            layers.clear();
            terrain.getBlendmaps(1.f, Misc::Vec2f(.5f, .5f), maps, layers, ESM::RefId(ESM::FormId{ 60, 0 }));
        };
        for (auto& quad : terrain.mLand.mTextures)
        {
            quad.base.formId = 77;
            auto& missing = quad.layers.emplace_back();
            missing.texture.formId = 98;
            missing.data.push_back({ 18, 0, 0, 1.f });
        }
        sample();
        check(layers.size() == 1 && layers[0].mDiffuseMap.value() == "fallback.dds" && maps.empty(),
            "Missing LAND texture did not use a single default layer");
        for (auto& quad : terrain.mLand.mTextures)
        {
            auto& valid = quad.layers.emplace_back();
            valid.texture.formId = 1;
            valid.data.push_back({ 18, 0, 0, .5f });
        }
        sample();
        check(
            layers.size() == 2 && maps.size() == 2 && std::ranges::find(maps[1].mPixels, 127) != maps[1].mPixels.end(),
            "Valid overlay lost after missing texture");
        for (auto& quad : terrain.mLand.mTextures)
            quad.base.formId = 1;
        sample();
        check(layers.size() == 1 && maps.empty(), "Duplicate LAND layer blended against itself");
    }

    void checkRegions()
    {
        using Region = ESM4::Region;
        Region first{}, second{};
        first.mCategories[Region::RDAT_Map] = Region::RegionData{ 4, 0, 255, 0 };
        second.mCategories[Region::RDAT_Map] = Region::RegionData{ 4, 1, 0, 0 };
        first.mCategories[Region::RDAT_Sound] = Region::RegionData{ 7, 0, 10, 0 };
        const std::array<ESM::FormId, 2> refs{ { { 1, 0 }, { 2, 0 } } };
        auto lookup = [&](ESM::FormId id) { return id.mIndex == 1 ? &first : &second; };
        check(Region::select(refs, Region::RDAT_Map, lookup) == &second
                && Region::select(refs, Region::RDAT_Sound, lookup) == &first
                && !Region::select(refs, Region::RDAT_Weather, lookup),
            "Region categories or overrides crossed");
        Region::RegionSound sound{};
        sound.mFlags = 3;
        check(sound.allowed(1, 4, 240, 10) && !sound.allowed(1, 10, 240, 10) && !sound.allowed(4, 4, 240, 10),
            "Region weather or overnight window failed");
    }

    void checkFace()
    {
        Nif::FaceControls::Axis age{ { 3, 4 }, 20 };
        std::vector<float> weights{ 0, 0 };
        age.set(weights, 45);
        check(std::abs(age.project(weights) - 45) < .0001f, "Age control did not reach its target");
        std::string data(64, 0);
        data.replace(0, 8, "FREGT003");
        data[8] = 2;
        data[12] = data[16] = 1;
        // Two bottom-up rows in each of three signed RGB planes.
        data.append("\0\0\x80\x3f\x00\x03\x00\xfe\x00\x01", 10);
        std::istringstream stream(data);
        const auto basis = Nif::TextureBasis::read(stream);
        Render::Texture base;
        base.mWidth = base.mHeight = 1;
        base.mPixels = { 254, 1, 20, 55 };
        const auto texture = basis.compose(base, std::array<float, 1>{ 2 }, nullptr);
        check(
            texture->mPixels == std::vector<std::uint8_t>({ 255, 0, 22, 55, 254, 1, 20, 55 }) && base.mPixels[0] == 254,
            "EGT orientation, channels, clipping, alpha or shared skin changed");
        auto cache = std::make_shared<Render::Texture>();
        cache->mWidth = 1;
        cache->mHeight = 2;
        cache->mPixels = { 130, 125, 128, 127, 127, 127, 127, 127 };
        const std::array<float, 1> gains{ 2 };
        check(basis.matches(*cache, gains) && basis.compose(base, gains, nullptr, cache.get())->mPixels == texture->mPixels,
            "Baked face did not reproduce procedural complexion");
        check(!basis.matches(*cache, std::array<float, 1>{ -40 }), "Stale face cache accepted");
        auto low = std::make_shared<Render::Texture>(base);
        auto high = std::make_shared<Render::Texture>(base);
        low->mPixels = { 128, 128, 255, 20 };
        high->mPixels = { 255, 128, 128, 60 };
        const auto blend = Render::blendDetail(low, high, .5f, true);
        check(blend->mPixels[0] >= 217 && blend->mPixels[2] >= 217 && blend->mPixels[3] == 40,
            "Normal blending lost unit length or gloss");
        check(Render::blendDetail(low, high, .5f, false)->mPixels[0] == 192
                && Render::blendDetail(low, nullptr, .5f, false) == low
                && Render::blendDetail(low, high, 1.f, true) == high,
            "Age detail interpolation lost an endpoint");
        std::istringstream truncated(data.substr(0, data.size() - 1));
        try
        {
            Nif::TextureBasis::read(truncated);
            throw std::logic_error("Truncated EGT accepted");
        }
        catch (const std::runtime_error&)
        {
        }
    }

    void checkMaterialsAndSound()
    {
        check(Nif::variantNormal(VFS::Path::NormalizedView("textures/rock/stone_green.dds")).value()
                == "textures/rock/stone_n.dds",
            "Diffuse variants must share a normal map");
        glm::vec4 diffuse(.4f), ambient(.3f), specular(.2f);
        Nif::applyMaterialRules(diffuse, ambient, specular, false, true, false);
        check(diffuse == glm::vec4(.4f) && specular == glm::vec4(.2f), "Legacy material changed");
        Nif::applyMaterialRules(diffuse, ambient, specular, true, true, false);
        check(diffuse == glm::vec4(1, 1, 1, .4f) && specular == glm::vec4(1, 1, 1, .2f), "Lost alpha or gloss");
        Nif::applyMaterialRules(diffuse, ambient, specular, true, false, false);
        check(specular == glm::vec4(0), "Unmapped surface retained specular color");
        Nif::applyMaterialRules(diffuse, ambient, specular, true, true, true);
        check(diffuse.x == 1, "Mapped surface inherited an emissive-only vertex mode");
        Nif::applyMaterialRules(diffuse, ambient, specular, true, false, true);
        check(diffuse == glm::vec4(0, 0, 0, .4f) && ambient == glm::vec4(0), "Emissive surface lit twice");

        ESM4::Sound::SNDX data{};
        data.staticAttenuation = 2000;
        data.minAttenuation = 2;
        data.maxAttenuation = 9;
        const auto params = ESM4::soundParams(data);
        check(std::abs(params.mVolume - .1f) < .0001f && params.mNear == 10 && params.mFar == 900,
            "Bad sound attenuation");
    }

    void checkCurves()
    {
        auto positions = std::make_shared<Nif::Vector3KeyMap>();
        positions->mInterpolationType = Nif::InterpolationType_Linear;
        positions->mKeys = { { 0, { Misc::Vec3f(), {}, {} } }, { .5f, { Misc::Vec3f(1, 0, 0), {}, {} } },
            { 1, { Misc::Vec3f(10, 0, 0), {}, {} } } };
        auto percent = std::make_shared<Nif::FloatKeyMap>();
        percent->mInterpolationType = Nif::InterpolationType_Linear;
        percent->mKeys = { { 0, { 0, 0, 0 } }, { 1, { 1, 0, 0 } } };
        using Path = Nif::NiPathController;
        Nif::PathSampler curve(Nif::Vec3Interpolator(positions), Nif::FloatInterpolator(percent),
            Path::Flag_ConstVelocity | Path::Flag_OpenCurve | Path::Flag_Follow, 1, 0);
        const auto key = curve.sample(.5f);
        check(key.mTranslation && std::abs(key.mTranslation->x - 5) < .002f && key.mRotation
                && (*key.mRotation * glm::dvec3(0, 1, 0)).x > .999,
            "Uneven path lost speed or follow axis");

        auto rotations = std::make_shared<Nif::QuaternionKeyMap>();
        rotations->mInterpolationType = Nif::InterpolationType_Quadratic;
        const glm::dquat start(1, 0, 0, 0);
        const auto end = glm::angleAxis(1., glm::dvec3(0, 0, 1));
        rotations->mKeys = { { 0, { start, {}, {} } }, { 1, { -end, {}, {} } } };
        Nif::rotationControls(
            rotations->mKeys, [](auto& entry) -> auto& { return entry.second; });
        const Nif::QuaternionInterpolator sample(rotations);
        check(glm::dot(sample.interpKey(.5f), glm::angleAxis(.5, glm::dvec3(0, 0, 1))) > .99999
                && glm::dot(sample.interpKey(1), end) > .99999,
            "Quaternion interpolation took the long arc");
        std::vector<Nif::TCBKey<glm::dquat>> tcb(3);
        tcb[0].mValue = start;
        tcb[1].mValue = -end;
        tcb[1].mTime = .25f;
        tcb[1].mA = tcb[1].mD = 1;
        tcb[2].mValue = start;
        tcb[2].mTime = 1;
        Nif::rotationControls(
            tcb, [](auto& entry) -> auto& { return entry; });
        check(std::abs(glm::length(tcb[1].mInTan) - 1) < 1e-6 && std::abs(glm::length(tcb[1].mOutTan) - 1) < 1e-6
                && glm::dot(tcb[1].mInTan, tcb[1].mOutTan) < .9999,
            "Uneven TCB controls were collapsed");
    }

    void checkNativePose()
    {
        auto model = std::make_shared<Resource::SceneModel>();
        model->mScene.mNodes.resize(2);
        model->mScene.mRoots = { 0 };
        model->mScene.mNodes.front().mChildren.push_back({ 1 });
        model->mSwitches.push_back(0);
        model->mScene.mNodes.front().mChildren.front().mEnabled = false;
        model->mScene.mNodes.back().mId = 12;
        model->mNames = { "base", "door" };
        check(model->hasSwitch("base") && model->select("base", 8) && !model->select("base", 0),
            "Native switch did not select the default branch");
        model->mTracks.push_back({ 0, Resource::AnimationTrack(track()), true });
        model->mTracks.push_back({ 1, Resource::AnimationTrack(track()), false });
        SceneUtil::ActorBindings bindings(model);
        MWRender::AnimationPose pose(bindings);
        pose.update(0.5, {}, 0.25f);
        const auto target = bindings.scene().record(11);
        check(target && bindings.scene().transform(target)[3] == glm::dvec4(3, 4.5, 6, 1),
            "Native collision record did not follow independent clocks");
        check((*model->mScene.mNodes.back().mLocal)[3].x == 1., "Pose did not publish to the native scene");
        auto clips = std::make_shared<Resource::Clips>();
        auto& clip = clips->emplace_back();
        clip.mStop = 2.f;
        clip.mChannels["door"] = { { 0.f, {} }, { 2.f, { { 2, 4, 6 }, { 1, 0, 0, 0 }, { 3, 5, 7 } } } };
        auto imported = std::make_shared<Resource::AnimationTrack>(clips, "door");
        pose.bind(
            target, imported, std::make_shared<SceneUtil::FrameTimeSource>(), { "open", "start" }, nullptr, false);
        pose.update(1., {});
        const auto& local = bindings.scene().local(target);
        check(local[0][0] == 2 && local[1][1] == 3 && local[2][2] == 4 && local[3].z == 3,
            "Native named track lost non-uniform scale");
    }

    void checkPose()
    {
        auto model = std::make_shared<Resource::SceneModel>();
        model->mScene.mNodes.resize(2);
        model->mScene.mRoots = { 0 };
        model->mScene.mNodes.front().mChildren.push_back({ 1 });
        model->mScene.mNodes.back().mId = 5;
        model->mNames = { "root", "hand" };
        model->mTracks.push_back({ 1, Resource::AnimationTrack(track()), true });
        SceneUtil::ActorBindings bindings(model);
        const auto& scene = bindings.scene();
        const auto id = scene.record(4);
        MWRender::AnimationPose pose(bindings);
        pose.bind(bindings.find("root"), std::make_shared<Resource::AnimationTrack>(track()),
            std::make_shared<SceneUtil::FrameTimeSource>(), { "walk", "start" }, nullptr, true);
        const glm::vec3 accumulate(1, 1, 0);
        pose.update(0.5, accumulate);
        check(scene.transform(id)[3] == glm::dvec4(2, 3, 8, 1), "Root accumulation or embedded track failed");
        check((*model->mScene.mNodes[1].mLocal)[3] == glm::dvec4(2, 3, 4, 1), "Hand pose was not published");
        check(!pose.rotate(id, true), "Procedural track bound without required clip");

        const auto part = bindings.mount(id, std::make_shared<Resource::SceneModel>(), glm::dmat4(1.));
        const auto presentation = bindings.presentation();
        pose.rotate(part, false)->setOffset(Misc::Vec3f(0, 1, 0));
        pose.update(1., accumulate);
        pose.update(1., accumulate);
        check(bindings.presentation() == presentation && presentation->mScene.mNodes.back().mAttachment == part
                && presentation->mScene.mNodes.back().mLocal == scene.local(part),
            "Presentation missed a procedural attachment offset");
        check(scene.transform(part)[3] == glm::dvec4(4, 7, 16, 1), "Aim offset accumulated between samples");
        pose.clearTracks();
        check(scene.local(part)[3] == glm::dvec4(0, 0, 0, 1), "Stale offset after clearing tracks");
        pose.rotate(part, false)->setOffset(Misc::Vec3f(0, 1, 0));
        bindings.unmount(part);
        const auto replacement = bindings.mount(id, std::make_shared<Resource::SceneModel>(), glm::dmat4(1.));
        pose.update(0.5, accumulate);
        check(
            scene.transform(replacement)[3] == scene.transform(id)[3], "Reused scene slot inherited an old aim offset");
        pose.clearTracks();
        pose.update(0., accumulate);
        check(scene.local(id)[3] == glm::dvec4(0, 0, 0, 1), "Clearing a clip also cleared the authored track");
    }
}

int main()
{
    try
    {
        checkPose();
        checkFace();
        checkRegions();
        checkTerrain();
        checkMaterialsAndSound();
        checkCurves();
        checkNativePose();
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
