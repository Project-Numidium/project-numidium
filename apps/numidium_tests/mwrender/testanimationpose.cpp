#include <apps/numidium/mwrender/animblendcontroller.hpp>
#include <apps/numidium/mwrender/rotatecontroller.hpp>
#include <components/nifosg/controller.hpp>
#include <components/nifosg/matrixtransform.hpp>
#include <components/resource/scenemodel.hpp>
#include <components/sceneutil/actorbindings.hpp>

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
        data.mTranslations->mKeys = { { 0.f, { osg::Vec3f(), {}, {} } }, { 1.f, { osg::Vec3f(4, 6, 8), {}, {} } } };
        return data;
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
        check(!bindings.node(target) && bindings.scene().transform(target)[3] == glm::dvec4(3, 4.5, 6, 1),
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
        osg::ref_ptr<NifOsg::MatrixTransform> root = new NifOsg::MatrixTransform;
        osg::ref_ptr<NifOsg::MatrixTransform> hand = new NifOsg::MatrixTransform;
        root->addChild(hand);
        osg::ref_ptr<NifOsg::KeyframeController> embedded = new NifOsg::KeyframeController(track());
        hand->addUpdateCallback(embedded);
        hand->setUserValue("recordIndex", 4u);
        SceneUtil::ActorBindings bindings(*root);
        const auto& scene = bindings.scene();
        const auto id = scene.record(4);
        SceneUtil::AssignControllerSourcesVisitor assign(std::make_shared<SceneUtil::FrameTimeSource>());
        bindings.visitControllers(id, assign);
        MWRender::AnimationPose pose(bindings);
        pose.bind(bindings.index(*root), std::make_shared<Resource::AnimationTrack>(track()),
            std::make_shared<SceneUtil::FrameTimeSource>(), { "walk", "start" }, nullptr, true);
        const glm::vec3 accumulate(1, 1, 0);
        pose.update(0.5, accumulate);
        check(!root->getUpdateCallback() && !hand->getUpdateCallback(), "Pose still depends on callback traversal");
        check(scene.transform(id)[3] == glm::dvec4(2, 3, 8, 1), "Root accumulation or embedded track failed");
        check(hand->getMatrix().getTrans() == osg::Vec3d(2, 3, 4), "Compatibility pose was not published");
        check(!pose.rotate(id, true), "Procedural track bound without required clip");

        osg::ref_ptr<osg::MatrixTransform> weapon = new osg::MatrixTransform;
        const auto part = bindings.mount(*hand, *weapon);
        pose.rotate(part, false)->setOffset(osg::Vec3f(0, 1, 0));
        pose.update(1., accumulate);
        pose.update(1., accumulate);
        check(scene.transform(part)[3] == glm::dvec4(4, 7, 16, 1), "Aim offset accumulated between samples");
        pose.clearTracks();
        check(scene.local(part)[3] == glm::dvec4(0, 0, 0, 1), "Stale offset after clearing tracks");
        pose.rotate(part, false)->setOffset(osg::Vec3f(0, 1, 0));
        bindings.unmount(part);
        osg::ref_ptr<osg::MatrixTransform> other = new osg::MatrixTransform;
        const auto replacement = bindings.mount(*hand, *other);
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
        checkNativePose();
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
