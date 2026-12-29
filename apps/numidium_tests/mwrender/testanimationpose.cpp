#include <apps/numidium/mwrender/animblendcontroller.hpp>
#include <apps/numidium/mwrender/rotatecontroller.hpp>
#include <components/nifosg/controller.hpp>
#include <components/nifosg/matrixtransform.hpp>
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

    osg::ref_ptr<NifOsg::KeyframeController> track()
    {
        Nif::NiKeyframeData data;
        data.mTranslations = std::make_shared<Nif::Vector3KeyMap>();
        data.mTranslations->mInterpolationType = Nif::InterpolationType_Linear;
        data.mTranslations->mKeys = { { 0.f, { osg::Vec3f(), {}, {} } }, { 1.f, { osg::Vec3f(4, 6, 8), {}, {} } } };
        osg::ref_ptr<NifOsg::KeyframeController> result = new NifOsg::KeyframeController(data);
        result->setSource(std::make_shared<SceneUtil::FrameTimeSource>());
        return result;
    }

    void checkPose()
    {
        osg::ref_ptr<NifOsg::MatrixTransform> root = new NifOsg::MatrixTransform;
        osg::ref_ptr<NifOsg::MatrixTransform> hand = new NifOsg::MatrixTransform;
        root->addChild(hand);
        const auto embedded = track();
        embedded->setSource(nullptr);
        hand->addUpdateCallback(embedded);
        hand->setUserValue("recordIndex", 4u);
        SceneUtil::ActorBindings bindings(*root);
        const auto& scene = bindings.scene();
        const auto id = scene.record(4);
        SceneUtil::AssignControllerSourcesVisitor assign(std::make_shared<SceneUtil::FrameTimeSource>());
        bindings.visitControllers(id, assign);
        MWRender::AnimationPose pose(bindings);
        pose.bind(bindings.index(*root), *track(), { "walk", "start" }, nullptr, true);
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
        return 0;
    }
    catch (const std::exception& e)
    {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
