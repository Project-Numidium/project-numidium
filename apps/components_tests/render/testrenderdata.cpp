#include "../nif/node.hpp"
#include <components/misc/convert.hpp>
#include <components/sceneutil/detourdebugdraw.hpp>
#ifdef NUMIDIUM_TEST_EDITOR
#include <components/nifosg/nifloader.hpp>
#include <components/sceneutil/colladascene.hpp>
#include <components/sceneutil/controller.hpp>
#include <components/sceneutil/depth.hpp>
#include <components/sceneutil/editorconvert.hpp>
#include <components/sceneutil/material.hpp>
#include <components/sceneutil/morphgeometry.hpp>
#include <components/sceneutil/renderdata.hpp>
#include <components/sceneutil/riggeometry.hpp>
#include <components/sceneutil/riggeometryosgaextension.hpp>
#include <components/sceneutil/sharedstate.hpp>
#include <components/sceneutil/skeleton.hpp>
#include <components/sceneutil/visitor.hpp>
#include <osg/Geometry>
#include <osg/Image>
#include <osg/Switch>
#include <osgUtil/UpdateVisitor>
#endif
#include <components/sceneutil/viewportprojection.hpp>

#include <components/asset/collada.hpp>
#include <components/esm/quaternion.hpp>
#include <components/esm3/loadligh.hpp>
#include <components/esm4/loadligh.hpp>
#include <components/misc/framehistory.hpp>
#include <components/misc/pathhelpers.hpp>
#include <components/nif/niffile.hpp>
#include <components/nif/property.hpp>
#include <components/nif/renderdata.hpp>
#include <components/nif/texture.hpp>
#include <components/render/debuggeometry.hpp>
#include <components/render/hierarchy.hpp>
#include <components/render/image.hpp>
#include <components/render/lighting.hpp>
#include <components/resource/errormarker.hpp>
#include <components/resource/imagemanager.hpp>
#include <components/resource/keyframemanager.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenecontrollers.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/resource/scenemodel.hpp>
#include <components/sceneutil/actorbindings.hpp>
#include <components/sceneutil/controllersource.hpp>
#include <components/sceneutil/frameloop.hpp>
#include <components/sceneutil/lightcommon.hpp>
#include <components/sceneutil/placement.hpp>
#include <components/settings/sanitizerimpl.hpp>
#include <components/settings/settings.hpp>
#include <components/terrain/pagesource.hpp>
#include <components/toutf8/toutf8.hpp>
#include <components/vfs/bsaarchive.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/recursivedirectoryiterator.hpp>

#ifdef NUMIDIUM_TEST_VSG
#include "../../numidium/mwrender/vsgdiagnostics.hpp"
#include <vsg/core/Value.h>
#include <vsg/io/read.h>
#include <vsg/nodes/MatrixTransform.h>
#include <chrono>
#endif


#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace
{
    void check(bool ok, const char* message)
    {
        if (!ok)
            throw std::runtime_error(message);
    }

    void checkFrameLoop()
    {
        struct Presenter final : MyGUIPlatform::UiPresenter
        {
            Render::FrameTime mTime{};
            bool mUiOnly = false;
            void beforeInput() override {}
            bool ownsWorld() const override { return true; }
            void present(Render::FrameTime time, bool uiOnly) override
            {
                mTime = time;
                mUiOnly = uiOnly;
            }
            void capture(Screenshot) override {}
            void initialize(SDL_Window*) override {}
            void draw(std::span<const MyGUIPlatform::Batch>) override {}
        } presenter;

        constexpr unsigned gui = 1, world = 2, uiOnly = gui | 4;
        SceneUtil::FrameLoop loop(presenter, gui, uiOnly);
        int updates = 0, collections = 0;
        loop.mUpdateUi = [&] { ++updates; };
        presenter.setCollector([&] { ++collections; });
        loop.resize(0, 0);
        check(loop.width() == 1 && loop.height() == 1, "Minimized drawable must retain a valid aspect");
        loop.resize(1920, 1080);
        loop.advance(4.5);
        loop.update();
        loop.present();
        const auto first = presenter.mTime;
        check(loop.width() == 1920 && loop.height() == 1080 && first.mFrame == 1 && first.mSimulation == 4.5
                && first.mAdvance && !presenter.mUiOnly && updates == 1 && collections == 1,
            "World frame");
        loop.setCullMask(uiOnly);
        loop.setUpdateMask(world);
        loop.advance();
        loop.update();
        loop.present();
        check(presenter.mTime.mFrame == 2 && presenter.mTime.mReference >= first.mReference
                && presenter.mTime.mSimulation == first.mSimulation && presenter.mUiOnly && updates == 1
                && collections == 2,
            "Loading frame must preserve simulation time");
        loop.setCullMask(world);
        loop.setUpdateMask(gui);
        loop.advance(5.);
        loop.update();
        loop.present();
        check(!presenter.mUiOnly && updates == 2 && collections == 2 && presenter.mTime.mSimulation == 5.,
            "UI update and visibility masks must remain independent");
    }

    void checkActorScene()
    {
        const auto makeModel = [](std::string name, double x) {
            auto model = std::make_shared<Resource::SceneModel>();
            model->mNames.push_back(std::move(name));
            model->mScene.mRoots = { 0 };
            auto& root = model->mScene.mNodes.emplace_back();
            root.mLocal = glm::dmat4(1.);
            (*root.mLocal)[3].x = x;
            return model;
        };
        auto base = makeModel("base", 3.);
        base->mNames.push_back("Hand");
        base->mScene.mNodes.front().mChildren.push_back({ 1 });
        auto& bone = base->mScene.mNodes.emplace_back();
        bone.mId = 8;
        bone.mLocal = glm::dmat4(1.);
        (*bone.mLocal)[3].x = 4.;
        bone.mAbsolute = true;
        const SceneUtil::ActorBindings absolute(base);
        check(absolute.scene().transform(absolute.find("Hand"))[3].x == 4., "Absolute attachment transform");
        bone.mAbsolute = false;
        SceneUtil::ActorBindings bindings(base);
        const auto hand = bindings.find("hand");
        const auto& scene = bindings.scene();
        check(hand && scene.record(7) == hand && !scene.record(8), "Joint and record lookup");
        check(scene.transform(hand)[3].x == 7., "Collision transform omitted model root");
        auto weapon = makeModel("weapon", 1.);
        weapon->mScene.mNodes.front().mId = 8;
        const auto part = bindings.mount(hand, weapon, glm::dmat4(1.));
        const auto nested = bindings.mount(bindings.find("weapon", part), makeModel("ArrowBone", 0.), glm::dmat4(1.));
        const auto socket = bindings.find("arrowbone", part);
        check(scene.record(7) == hand && bindings.owns(part, nested) && bindings.owns(nested, socket),
            "Mounted asset replaced base collision or lost nested socket");
        auto local = scene.local(hand);
        local[3].x = 16.;
        bindings.publish(hand, local);
        check(scene.transform(nested)[3].x == 20. && scene.transform(scene.record(7))[3].x == 19.,
            "Collision and attachment disagree on sampled joint");
        bindings.unmount(part);
        check(
            !scene.contains(nested) && !scene.contains(part) && !bindings.find("ArrowBone") && !bindings.find("weapon"),
            "Unmount left stale indices");
        const auto reused = bindings.mount(hand, makeModel("replacement", 0.), glm::dmat4(1.));
        bindings.unmount(nested);
        bindings.unmount(socket);
        check(scene.contains(reused) && !scene.contains(nested) && !scene.contains(socket)
                && reused.mSlot == socket.mSlot,
            "A stale holder detached the replacement");
        bindings.unmount(reused);
        check(bindings.order().size() == 2, "Removed equipment retained in pose order");
    }

    void checkRig()
    {
        Render::Rig rig;
        rig.add({ "root", Render::NoParent });
        rig.add({ "arm", 0 });
        rig.add({ "hand", 1 });
        rig.add({ "HAND", 0 });
        rig.add({ "other", Render::NoParent });
        Render::RigPose pose;
        pose.reset(rig);
        check(pose.bind(rig, "Hand") == 2 && !pose.matrix(pose.bind(rig, "absent")), "Joint lookup");
        int samples = 0;
        const auto sample = [&](size_t i) {
            ++samples;
            glm::mat4 matrix(1.f);
            matrix[3].x = float(i + 1);
            if (i == 0)
                matrix[0].x = 2.f;
            return matrix;
        };
        pose.update(rig, 0, sample);
        pose.update(rig, 0, sample);
        check(samples == 3 && (*pose.matrix(2))[3].x == 11, "Pose order, frame zero or unused joint sampled");
        pose.bind(rig, "other");
        pose.update(rig, 0, sample);
        check((*pose.matrix(4))[3].x == 5, "Same-frame attachment was not sampled");
        pose.reset(rig);
        pose.bind(rig, "arm");
        samples = 0;
        pose.update(rig, 0, sample);
        check(samples == 2, "Reset retained a detached joint");

        const auto key = Render::blendKey({ glm::vec3(8), std::nullopt, 0.f }, {}, { 1., 0., 0., 0. }, .25f);
        check(key.mTranslation == glm::vec3(2) && !key.mRotation && key.mScale == 0.f, "Partial animation channels");
        const auto offset = Render::attachmentOffset({ 2, 3, 4 }, { 1, 0, 0, 0 }, true);
        check(offset * glm::vec4(1, 0, 0, 1) == glm::vec4(1, 3, 4, 1), "Mirrored attachment offset");
        const Render::Part parts[] = { { "base", Render::NoParent, false }, { "Foot", 0, false },
            { "Tri Foot01", 1, true }, { "foot02", 1, true }, { "Tri Hand", 0, true }, { "Foot rigid", 0, false },
            { "TRI Foot03", 0, true } };
        check(Render::selectParts(parts, "fOOt", "tri ") == std::vector<size_t>{ 1, 6 }, "Skin group selection");
    }

#ifdef NUMIDIUM_TEST_EDITOR
    void checkSkinBinding()
    {
        osg::ref_ptr<SceneUtil::Skeleton> actor = new SceneUtil::Skeleton;
        osg::ref_ptr<osg::MatrixTransform> parent = new osg::MatrixTransform(osg::Matrix::translate(2., 0., 0.));
        osg::ref_ptr<osg::MatrixTransform> hand = new osg::MatrixTransform(osg::Matrix::translate(1., 0., 0.));
        hand->setName("Hand");
        parent->addChild(hand);
        actor->addChild(parent);
        check(SceneUtil::findGroup(*actor, "hand") == hand.get(), "Editor attachment endpoint");

        auto mesh = std::make_shared<Render::Mesh>();
        mesh->mPositions = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } };
        mesh->mIndices = { 0, 1, 2 };
        osg::ref_ptr<SceneUtil::RigGeometry> part = new SceneUtil::RigGeometry;
        Render::Skin skin;
        skin.mBones.push_back({ "HAND", { {}, 2.f } });
        skin.setInfluences({ { { 0, 1.f } }, { { 0, 1.f } }, { { 0, 1.f } } });
        mesh->mSkin = std::move(skin);
        part->setMesh(mesh);
        actor->addChild(part);

        osgUtil::UpdateVisitor update;
        update.setTraversalNumber(1);
        actor->accept(update);
        Render::Hierarchy scene;
        auto& node = scene.mNodes.emplace_back();
        scene.mRoots.push_back(0);
        node.mMesh = part->mesh();
        node.mDeformation = std::make_unique<Render::Deformation>();
        auto& palette = node.mDeformation->mPose;
        palette.resize(mesh->mSkin->mBones.size());
        const auto verify = [&](float x) {
            node.mLocal = glm::dmat4(part->pose(palette, 1));
            check(node.mMesh == mesh, "Skin mesh was copied");
            check(palette.at(0)[3].x == x, "Skin retained a stale pose");
            check(Render::pick(scene, { x + .2, .2, 1. }, { x + .2, .2, -1. }).has_value(), "Deformed skin pick");
        };
        verify(3.f);
        actor->removeChild(parent);
        osg::ref_ptr<osg::MatrixTransform> replacement = new osg::MatrixTransform(osg::Matrix::translate(9., 0., 0.));
        replacement->setName("Hand");
        actor->addChild(replacement);
        actor->accept(update);
        verify(9.f);
        check(mesh->mPositions.front() == glm::vec3(0), "Skinning changed the template");

        osg::ref_ptr<SceneUtil::Skeleton> other = new SceneUtil::Skeleton;
        hand->setMatrix(osg::Matrix::translate(16., 0., 0.));
        parent->removeChild(hand);
        other->addChild(hand);
        actor->removeChild(part);
        other->addChild(part);
        actor = other;
        actor->accept(update);
        verify(16.f);
    }

    void checkFaceBinding()
    {
        auto mesh = std::make_shared<Render::Mesh>();
        mesh->mPositions = { { 1, 2, 3 }, { 2, 3, 4 }, { 0, 0, 0 } };
        mesh->mIndices = { 0, 1, 2 };
        mesh->mMorphs = { mesh->mPositions, { { 0, 0, 4 } } };
        osg::ref_ptr<SceneUtil::MorphGeometry> face = new SceneUtil::MorphGeometry;
        face->setMesh(mesh);
        osg::ref_ptr<SceneUtil::MorphGeometry> copy = new SceneUtil::MorphGeometry(*face, osg::CopyOp::SHALLOW_COPY);
        face->setWeight(1, .5f);
        check(copy->weights()[1] == 0.f && copy->mesh() == mesh, "Cloned face lost shared mesh or private weights");
        check(face->getBoundingBox().zMax() == 7.f, "Morph bounds");
        Render::Deformation shape;
        const auto vertex = [&] {
            shape.morph(*face->mesh(), face->weights());
            return shape.mPositions.front();
        };
        check(vertex().z == 5.f, "Animated morph");
        face->setWeight(1, 0.f);
        check(vertex().z == 3.f, "Morph reset");
    }
#endif

    void checkMarkers(const std::filesystem::path& selection)
    {
        for (const auto* ext : { "osg", "osgt", "osgb", "osgx", "osg2" })
            check(Misc::isLegacySceneExtension(ext), "Legacy scene accepted");
        check(!Misc::isLegacySceneExtension("nif") && !Misc::isLegacySceneExtension("dae"), "Invalid format filter");
#ifdef NUMIDIUM_TEST_EDITOR
        auto error = NifOsg::Loader::load(*Resource::readEmbeddedErrorMarker(), nullptr, nullptr);
        check(error && error->getBound().valid(), "Missing fallback geometry");
#endif

        constexpr VFS::Path::NormalizedView markerPath("selectionmarker.nif");
        auto data = std::make_shared<Nif::NIFFile>(markerPath);
        auto& file = *data;
        Nif::Reader(file, nullptr).parse(std::make_unique<std::ifstream>(selection, std::ios::binary));
#ifdef NUMIDIUM_TEST_EDITOR
        auto marker = NifOsg::Loader::load(file, nullptr, nullptr);
        check(marker && marker->getBound().valid(), "Missing editor geometry");
#endif
#ifdef NUMIDIUM_TEST_VSG
        const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto path = std::filesystem::temp_directory_path() / ("numidium-marker-" + std::to_string(id) + ".vsgt");
        VFS::Manager vfs;
        Resource::ImageManager images(&vfs, 0);
        auto placement = std::make_shared<SceneUtil::Placement>();
        placement->setStaticModel(Resource::buildSceneModel(Nif::NIFFilePtr(data), markerPath, images), true);
        SceneUtil::PlacementSource source;
        source.setRoots(std::span(&placement, 1));
        MWRender::writeVsgHierarchy(source.snapshot(), path);
        const auto snapshot = vsg::read_cast<vsg::Group>(vsg::Path(path.native()));
        check(snapshot && snapshot->children.size() == 1, "Invalid VSG export");
        std::string name;
        const auto* root = snapshot->children.front()->cast<vsg::Group>();
        check(root && root->children.size() == 1, "Missing exported NIF root");
        const auto* arrows = root->children.front()->cast<vsg::MatrixTransform>();
        check(arrows && arrows->getValue("name", name) && name == "unitArrows" && arrows->children.size() == 3
                && std::abs(arrows->matrix[0][0] - 253.52) < 1e-4,
            "VSG export lost marker transforms");
        std::filesystem::remove(path);
#endif
#ifdef NUMIDIUM_TEST_EDITOR
        const auto nodes = SceneUtil::mapJoints(SceneUtil::indexJoints(*marker));
        for (const auto* group : { "unitArrows", "moveMarkers", "scaleMarkers", "rotateMarkers" })
            check(nodes.contains(group), "Missing marker group");
        for (const auto* suffix : { "_Axis", "_Wall", "_Axis_Scale", "_Wall_Scale", "_Axis_Rot" })
            for (const auto* prefix : { "X", "Y", "Z" })
                check(nodes.contains(std::string(prefix) + suffix), "Missing marker handle");

        struct Materials final : osg::NodeVisitor
        {
            Materials()
                : osg::NodeVisitor(TRAVERSE_ALL_CHILDREN)
            {
            }
            std::map<std::string, int> mCounts;
            void apply(osg::MatrixTransform& node) override
            {
                const auto* state = node.getStateSet();
                if (state && state->getAttribute(osg::StateAttribute::MATERIAL))
                    ++mCounts[node.getName()];
                traverse(node);
            }
        } materials;
        marker->accept(materials);
        for (const std::string color : { "red", "green", "blue" })
            check(materials.mCounts.at(color + "-material") == 5 && materials.mCounts.at(color + "_alpha-material") == 2,
                "Missing marker surfaces");
#endif
    }

    void checkVectorSettings()
    {
        using Settings::Manager;
        Manager::setString("sky rtt resolution", "Fog", "512 256");
        check(Manager::getVector2("sky rtt resolution", "Fog") == glm::vec2(512, 256), "read sky resolution");
        Manager::setVector2("sky rtt resolution", "Fog", { 128, 64 });
        check(Manager::getString("sky rtt resolution", "Fog") == "128 64", "write sky resolution");

        constexpr auto key = "default actor pathfind half extents";
        Manager::setVector3(key, "Game", { 0, -1, 3.5f });
        check(Manager::getString(key, "Game") == "0 -1 3.5", "write pathfinding extents");
        const auto minimum = Settings::makeMaxStrictSanitizerVec3f(glm::vec3(0));
        const auto extents = minimum->apply(Manager::getVector3(key, "Game"));
        check(extents.x > 0 && extents.y > 0 && extents.z == 3.5f, "strict pathfinding extent minimum");
    }

    void checkCollada()
    {
        std::istringstream xml(R"(<COLLADA xmlns="http://www.collada.org/2005/11/COLLADASchema" version="1.4.1">
          <asset><up_axis>Z_UP</up_axis></asset>
          <library_geometries><geometry id="triangle"><mesh>
          <source id="positions"><float_array id="coords" count="9">0 0 0 1 0 0 0 1 0</float_array>
          <technique_common><accessor source="#coords" count="3" stride="3">
          <param name="X" type="float"/><param name="Y" type="float"/><param name="Z" type="float"/>
          </accessor></technique_common></source>
          <vertices id="verts"><input semantic="POSITION" source="#positions"/></vertices>
          <triangles count="1"><input semantic="VERTEX" source="#verts" offset="0"/><p>0 1 2</p></triangles>
          </mesh></geometry></library_geometries>
          <library_visual_scenes><visual_scene id="scene"><node id="shape" name="Triangle">
          <translate>2 3 4</translate><instance_geometry url="#triangle"/>
          <extra type="Node"><technique profile="OpenSceneGraph"><Descriptions>
          <Description>bodypart</Description></Descriptions></technique></extra>
          </node></visual_scene></library_visual_scenes>
          <scene><instance_visual_scene url="#scene"/></scene></COLLADA>)");
        VFS::Manager vfs;
        Resource::ImageManager images(&vfs, 0);
        const VFS::Path::NormalizedView path("meshes/triangle.dae");
        auto asset = Asset::readCollada(path.value(), xml);
        const auto tagged = Resource::buildSceneModel(asset, path, images);
        check(tagged && !tagged->mMetadata.empty() && tagged->instantiate()->mMetadata == tagged->mMetadata,
            "Collada custom metadata was silently discarded");
        auto metadata = asset.mDescriptions;
        asset.mDescriptions.clear();
        const auto model = Resource::buildSceneModel(asset, path, images);
        check(model && model->mNames.size() == model->mScene.mNodes.size(), "Native Collada template");
        auto first = model->instantiate();
        auto second = model->instantiate();
        check(first->mScene.mNodes.back().mMesh
                && first->mScene.mNodes.back().mMesh == second->mScene.mNodes.back().mMesh,
            "Native instances should share geometry");
        auto placement = std::make_shared<SceneUtil::Placement>();
        placement->setStaticModel(first, true);
        placement->setPosition({ 5, 0, 0 });
        SceneUtil::PlacementSource source;
        source.setRoots(std::span(&placement, 1));
        const auto& initial = source.sample({ 1, 0., 0., false });
        check(placement->children().empty() && initial.mNodes.size() == first->mScene.mNodes.size() + 1,
            "Presentation materialized a second scene tree");
        const auto id = initial.mNodes.back().mId;
        const glm::dvec3 eye(7.2, 3.2, 6), end(7.2, 3.2, 2);
        check(Render::pick(initial, eye, end).has_value() && placement->pick(eye, end, ~0u), "Native placement pick");
        SceneUtil::ActorBindings native(first);
        const auto joint = native.order().front();
        auto matrix = native.scene().local(joint);
        matrix[3].x += 10;
        native.publish(joint, matrix);
        first->updateBounds();
        const auto& moved = source.sample({ 2, 0., 0., false });
        check(moved.mNodes.back().mId == id && !Render::pick(moved, eye, end) && !placement->pick(eye, end, ~0u),
            "Stale pose or unstable native identity");
        placement->setStaticModel(second, true);
        const auto& replaced = source.sample({ 3, 0., 0., false });
        check(replaced.mNodes.back().mId != id && Render::pick(replaced, eye, end)
                && source.source(replaced.mNodes.size() - 1) == placement.get(),
            "Native instance replacement");
        placement->setStaticModel(nullptr);
        check(source.sample({ 4, 0., 0., false }).mNodes.size() == 1, "Native instance removal");
        auto& control = second->mScene.mNodes.front();
        second->mSwitches.push_back(0);
        const auto& name = second->mNames.front();
        check(second->hasSwitch(name) && !second->hasSwitch("missing"), "Native switch lookup");
        control.mChildren.push_back({ control.mChildren.front().mIndex, false });
        check(second->select(name, 1) && !control.mChildren.front().mEnabled && control.mChildren.back().mEnabled
                && !second->select(name, 1) && second->select(name, 99) && control.mChildren.front().mEnabled
                && first->mScene.mNodes.front().mChildren.size() == 1,
            "Native switch selection, fallback and instance isolation");
        // Read the animated asset through Assimp and retain only the native tracks after import.
        std::string motion = xml.str();
        motion.replace(motion.find("<translate>"), 11, R"(<translate sid="location">)");
        motion.insert(motion.find("<library_visual_scenes>"), R"(
          <library_animations><animation id="movement">
          <source id="times"><float_array id="seconds" count="2">0 1</float_array>
          <technique_common><accessor source="#seconds" count="2" stride="1">
          <param name="TIME" type="float"/></accessor></technique_common></source>
          <source id="positionsX"><float_array id="units" count="2">2 6</float_array>
          <technique_common><accessor source="#units" count="2" stride="1">
          <param name="X" type="float"/></accessor></technique_common></source>
          <sampler id="linear"><input semantic="INPUT" source="#times"/>
          <input semantic="OUTPUT" source="#positionsX"/></sampler>
          <channel source="#linear" target="shape/location.X"/>
          </animation></library_animations>)");
        std::istringstream animated(motion);
        const auto clips = Resource::readClips(Asset::readCollada(path.value(), animated));
        check(!clips->empty() && clips->front().mChannels.contains("Triangle"), "Missing Collada channel");
        const Resource::AnimationTrack channel(clips, "Triangle");
        check(glm::length(channel.translation(.5f) - glm::vec3(4, 3, 4)) < .001f, "Collada timing or bind translation");
        asset.mDescriptions = std::move(metadata);
#ifdef NUMIDIUM_TEST_EDITOR
        auto node = SceneUtil::instantiateCollada(asset, path, images);
        SceneUtil::FindByNameVisitor find("Triangle");
        node->accept(find);
        check(find.mFoundNode && find.mFoundNode->getNumDescriptions() == 1, "Collada node metadata");
        const auto& bound = node->getBound();
        check(bound.valid() && std::abs(bound.center().z() - 4.f) < .001f, "Collada transform or hierarchy");
#endif

        // The same triangle as a weighted attachment. The model's skeleton must be stripped
        // while the mesh and its influences survive for binding to the character skeleton.
        std::string skin = xml.str();
        skin.insert(skin.find("<library_visual_scenes>"), R"(
          <library_controllers><controller id="skin"><skin source="#triangle">
          <source id="joints"><Name_array id="names" count="1">Bip01</Name_array>
          <technique_common><accessor source="#names" count="1" stride="1">
          <param name="JOINT" type="Name"/></accessor></technique_common></source>
          <source id="binds"><float_array id="inv" count="16">1 0 0 0 0 1 0 0 0 0 1 0 0 0 0 1</float_array>
          <technique_common><accessor source="#inv" count="1" stride="16">
          <param name="TRANSFORM" type="float4x4"/></accessor></technique_common></source>
          <source id="weights"><float_array id="values" count="1">1</float_array>
          <technique_common><accessor source="#values" count="1" stride="1">
          <param name="WEIGHT" type="float"/></accessor></technique_common></source>
          <joints><input semantic="JOINT" source="#joints"/><input semantic="INV_BIND_MATRIX" source="#binds"/></joints>
          <vertex_weights count="3"><input semantic="JOINT" source="#joints" offset="0"/>
          <input semantic="WEIGHT" source="#weights" offset="1"/>
          <vcount>1 1 1</vcount><v>0 0 0 0 0 0</v></vertex_weights>
          </skin></controller></library_controllers>)");
        skin.insert(skin.find("<node"), R"(<node id="root" name="Bip01" sid="Bip01" type="JOINT"/>)");
        constexpr std::string_view instance = R"(<instance_geometry url="#triangle"/>)";
        skin.replace(skin.find(instance), instance.size(),
            R"(<instance_controller url="#skin"><skeleton>#root</skeleton></instance_controller>)");
        std::istringstream weighted(skin);
        auto weightedAsset = Asset::readCollada(path.value(), weighted);
        const auto weightedModel = Resource::buildSceneModel(weightedAsset, path, images);
        check(weightedModel && weightedModel->mSkinned, "Missing native Collada skin");
        const auto mounted = weightedModel->instantiate("Arm");
        check(mounted && mounted->mSkinned && !mounted->hasNode("Bip01"), "Collada part kept its source rig");
        const auto skinInstance = weightedModel->instantiate();
        const auto mesh = std::ranges::find_if(
            skinInstance->mScene.mNodes, [](const auto& node) { return node.mMesh && node.mMesh->mSkin.has_value(); });
        check(mesh != skinInstance->mScene.mNodes.end() && mesh->mDeformation
                && mesh->mMesh->mSkin->mBones.front().mName == "Bip01"
                && mesh->mMesh->mSkin->mInfluences.front().second.size() == 3,
            "Native Collada skin weights");
        SceneUtil::ActorBindings actor(skinInstance);
        actor.finishPose(0., 0.f);
        check(mesh->mDeformation->mPose.size() == 1 && mesh->mDeformation->mPose.front()[0].x == 1.f,
            "Native Collada skin palette");
#ifdef NUMIDIUM_TEST_EDITOR
        auto part = SceneUtil::instantiateCollada(weightedAsset, path, images);
        SceneUtil::FindByClassVisitor rigs("RigGeometryHolder");
        part->accept(rigs);
        check(rigs.mFoundNodes.size() == 1, "Collada skinned attachment");
        auto* holder = dynamic_cast<SceneUtil::RigGeometryHolder*>(rigs.mFoundNodes.front());
        check(holder && holder->getSourceRigGeometry()
                && holder->getSourceRigGeometry()->getInfluenceMap()
                && holder->getSourceRigGeometry()->getInfluenceMap()->at("Bip01").size() == 3,
            "Collada skin weights");
        SceneUtil::FindByNameVisitor root("Bip01");
        part->accept(root);
        check(!root.mFoundNode, "Collada body part retained its source skeleton");
#endif
    }

    void checkSceneControllers()
    {
        VFS::Manager vfs;
        Resource::ImageManager images(&vfs, 0);
        const auto marker = Resource::buildSceneModel(
            Resource::readEmbeddedErrorMarker(), VFS::Path::NormalizedView("meshes/marker_error.nif"), images);
        check(marker && marker->mHasGeometry && marker->mMax != marker->mMin, "Native error marker missing");

        Resource::SceneModel model;
        model.mNames = { "Surface" };
        model.mScene.mRoots = { 0 };
        auto& node = model.mScene.mNodes.emplace_back();
        node.mSurface = std::make_unique<Render::Surface>();
        node.mSurface->mColors.emplace();
        auto values = std::make_shared<Nif::FloatKeyMap>();
        values->mInterpolationType = Nif::InterpolationType_Linear;
        values->mKeys = { { 0.f, { 0.f, {}, {} } }, { 1.f, { 1.f, {}, {} } } };
        Nif::NiUVData uvData{};
        uvData.mKeyList[0] = values;
        uvData.mKeyList[1] = values;
        Nif::NiFloatData alphaData{};
        alphaData.mKeyList = values;
        Nif::NiVisData visibility{};
        visibility.mKeys = std::make_shared<std::vector<std::pair<float, bool>>>(
            std::initializer_list<std::pair<float, bool>>{ { 0.f, false }, { .5f, true } });
        Nif::NiUVController uv{};
        Nif::NiVisController vis{};
        Nif::NiAlphaController alpha{};
        const auto init = [](Nif::NiTimeController& c, Nif::RecordType type, Nif::NiTimeController* next) {
            c.mRecordType = type;
            c.mNext = next;
            c.mFlags = Nif::NiTimeController::Flag_Active;
            c.mPhase = c.mTimeStart = 0.f;
            c.mFrequency = c.mTimeStop = 1.f;
        };
        init(uv, Nif::RC_NiUVController, &vis);
        init(vis, Nif::RC_NiVisController, &alpha);
        init(alpha, Nif::RC_NiAlphaController, nullptr);
        uv.mData = &uvData;
        vis.mData = &visibility;
        vis.mInterpolator = nullptr;
        alpha.mData = &alphaData;
        alpha.mInterpolator = nullptr;
        Nif::NiMaterialProperty material{};
        material.mController = &uv;
        check(Resource::addControllers(model, 0, material, false, images) && model.mControllers.size() == 3,
            "Controller chain");
        SceneUtil::ActorBindings a(model.instantiate()), b(model.instantiate());
        a.finishPose(1., .25f);
        b.finishPose(1., .75f);
        auto first = a.presentation();
        auto second = b.presentation(.5f);
        const auto& surface = *first->mScene.mNodes.front().mSurface;
        check(!first->mScene.mNodes.front().mMask && second->mScene.mNodes.front().mMask
                && surface.mColors->mDiffuse.a == .25f
                && second->mScene.mNodes.front().mSurface->mColors->mDiffuse.a == .375f && (*surface.mUV)[3].x == -.25f
                && (*surface.mUV)[3].y == .25f,
            "Independent UV, visibility and fade");
        a.finishPose(2., 1.5f);
        check(a.presentation()->mScene.mNodes.front().mMask && surface.mColors->mDiffuse.a == .5f
                && node.mSurface->mColors->mDiffuse.a == 1.f,
            "Cycled material leaked back into the template");
    }

    void checkNativeParts()
    {
        using Model = Resource::SceneModel;
        auto skeleton = std::make_shared<Model>();
        skeleton->mNames = { "Root", "Hand" };
        skeleton->mScene.mNodes.resize(2);
        skeleton->mScene.mRoots = { 0 };
        skeleton->mScene.mNodes[0].mChildren.push_back({ 1 });
        skeleton->mScene.mNodes[1].mId = 42;
        Model extension;
        extension.mNames = { "hand", "Holster", "ArrowBone" };
        extension.mScene.mNodes.resize(3);
        extension.mScene.mNodes[0].mChildren.push_back({ 1 });
        extension.mScene.mNodes[1].mChildren.push_back({ 2 });
        extension.mScene.mNodes[1].mId = 51;
        extension.mCustomBones = { 1 };
        check(skeleton->appendBones(extension) && skeleton->hasNode("ArrowBone") && skeleton->mNames.size() == 4,
            "Custom bone subtree was not imported");
        auto host = std::make_shared<SceneUtil::Placement>();
        SceneUtil::ActorBindings bindings(skeleton);
        const auto hand = bindings.scene().record(41);
        glm::dmat4 translation(1.);
        translation[3].x = 5.;
        bindings.publish(hand, translation);
        const auto socketIndex = bindings.find("ArrowBone");
        check(bindings.owns(hand, socketIndex) && !bindings.scene().record(50)
                && bindings.scene().transform(socketIndex)[3].x == 5.,
            "Custom bones did not inherit the parent or leaked a record ID");
        auto mesh = std::make_shared<Render::Mesh>();
        mesh->mPositions = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } };
        mesh->mIndices = { 0, 1, 2 };
        mesh->mBounds = { {}, 1. };
        auto& skin = mesh->mSkin.emplace();
        skin.mBones.emplace_back().mName = "hand";
        skin.setInfluences(std::vector<Render::Skin::Weights>(3, { { 0, 1.f } }));
        Model asset;
        asset.mNames = { "Hand", "Tri Left", "Tri Right" };
        asset.mScene.mRoots = { 0 };
        asset.mScene.mNodes.resize(3);
        asset.mScene.mNodes[0].mChildren = { { 1 }, { 2 } };
        asset.mScene.mNodes[1].mMesh = mesh;
        asset.mScene.mNodes[2].mMesh = mesh;
        auto left = asset.instantiate("left");
        check(left && left->mScene.mNodes.size() == 1 && !asset.instantiate("unrelated"), "Native part selection");
        const auto slot = bindings.mount({}, left, glm::dmat4(1.));
        bindings.finishPose(0., 0.f);
        host->setStaticModel(bindings.presentation(), true);
        const auto& node = left->mScene.mNodes.front();
        check(node.mDeformation->mPose.front()[3].x == 5.f && host->staticModel()->mMin.x == 5.,
            "Skin did not bind to parent rig");
        SceneUtil::PlacementSource frame;
        frame.setRoots(std::span(&host, 1));
        glm::dvec3 from(5.25, .25, 1.), to(5.25, .25, -1.);
        check(Render::pick(frame.sample({ 2, 0., 0., false }), from, to) && host->pick(from, to, ~0u),
            "Native skin picking ignored deformation");
        const auto socket = bindings.find("Tri Left", slot);
        check(socket && bindings.owns(slot, socket), "Missing attachment socket");
        const auto arrow = bindings.mount(socket, std::make_shared<Model>(), glm::dmat4(1.));
        translation[3].x = 10.;
        bindings.publish(hand, translation);
        bindings.finishPose(1., 0.f);
        host->setStaticModel(bindings.presentation(), true);
        check(!Render::pick(frame.sample({ 3, 0., 0., false }), from, to)
                && node.mDeformation->mPose.front()[3].x == 10.f,
            "Stale native skin pose");
        bindings.unmount(slot);
        check(!bindings.scene().contains(arrow) && !bindings.find("Tri Left") && host->children().empty(),
            "Native socket survived removal");

        SceneUtil::ActorBindings indexed(skeleton->instantiate());
        auto anchor = indexed.find("ArrowBone");
        auto weapon = indexed.mount(anchor, asset.instantiate("left"), glm::dmat4(1.));
        auto nestedPart = indexed.mount(indexed.find("Tri Left", weapon), asset.instantiate("right"), glm::dmat4(1.));
        indexed.finishPose(1., 0.f);
        auto view = indexed.presentation();
        check(indexed.owns(anchor, weapon) && indexed.owns(weapon, nestedPart)
                && std::ranges::any_of(view->mScene.mNodes, [&](const auto& n) { return n.mAttachment == nestedPart; }),
            "Indexed equipment created a socket or lost picking identity");
        indexed.unmount(weapon);
        auto revised = indexed.presentation();
        check(!indexed.scene().contains(nestedPart) && revised != view && revised->mScene.mNodes.size() == 4,
            "Indexed equipment removal leaked a branch or mutated the retained view");

        Model face;
        face.mNames = { "Mouth" };
        face.mScene.mNodes.resize(1);
        face.mScene.mRoots = { 0 };
        auto head = std::make_shared<Render::Mesh>(*mesh);
        head->mSkin.reset();
        head->mMorphs = { head->mPositions, std::vector<glm::vec3>(3, { 0, 0, 2 }) };
        face.mScene.mNodes.front().mMesh = head;
        auto keys = std::make_shared<Nif::FloatKeyMap>();
        keys->mInterpolationType = Nif::InterpolationType_Linear;
        keys->mKeys = { { 0.f, { 0.f, {}, {} } }, { 1.f, { 1.f, {}, {} } } };
        Nif::NiGeomMorpherController ctrl{};
        ctrl.mTimeStart = ctrl.mPhase = 0.f;
        ctrl.mTimeStop = ctrl.mFrequency = 1.f;
        face.mMorphs.push_back(
            { 0, Nif::ControllerTime(&ctrl), true, { {}, Nif::FloatInterpolator(keys) }, {}, { 0, 0 } });
        face.mTextKeys.emplace(0.f, "talk: start");
        auto instance = face.instantiate();
        const auto replacement = bindings.mount({}, instance, glm::dmat4(1.));
        check(!bindings.textKeys(slot) && bindings.textKeys(replacement)->hasGroupStart("talk"), "Stale face keys");
        bindings.finishPose(.5, 0.f);
        check(instance->mScene.mNodes.front().mDeformation->mPositions[0].z == 1.f
                && !face.mScene.mNodes.front().mDeformation,
            "Morph did not preserve instance isolation");
        struct FaceClock final : SceneUtil::ControllerSource
        {
            float getValue(double) override { return .25f; }
        };
        bindings.setPartClock(replacement, std::make_shared<FaceClock>(), true);
        bindings.finishPose(.75, .75f);
        check(instance->mScene.mNodes.front().mDeformation->mPositions[0].z == .5f,
            "Head clock did not override autoplay");
        bindings.unmount(replacement);
    }

    void checkTerrainTopology()
    {
        for (unsigned flags : { 0u, 1u, 0x10u, 0x100u, 0x1000u, 0x1111u, 0x2121u })
        {
            Render::Mesh mesh;
            Terrain::buildTerrainTopology(9, flags, mesh);
            check(mesh.mUV.size() == 81 && mesh.mUV.front() == glm::vec2(0.f) && mesh.mUV.back() == glm::vec2(1.f),
                "Terrain UVs must cover the entire page");
            check(mesh.mIndices.size() % 3 == 0, "Incomplete terrain triangle");
            float area = 0.f;
            for (size_t i = 0; i < mesh.mIndices.size(); i += 3)
            {
                const auto a = mesh.mUV.at(mesh.mIndices[i]);
                const auto b = mesh.mUV.at(mesh.mIndices[i + 1]) - a;
                const auto c = mesh.mUV.at(mesh.mIndices[i + 2]) - a;
                area += std::abs(b.x * c.y - b.y * c.x) * .5f;
            }
            check(area == 1.f, "Terrain stitching left a hole or duplicated triangles");
        }
        Terrain::BlendMap blend(17);
        check(blend.mPixels.size() == 289 && std::ranges::all_of(blend.mPixels, [](auto c) { return c == 0; }),
            "Unpainted areas of a terrain blend map must be transparent");
    }

    void checkPlacements()
    {
        auto model = std::make_shared<Render::StaticModel>();
        auto mesh = std::make_shared<Render::Mesh>();
        mesh->mPositions = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } };
        mesh->mIndices = { 0, 1, 2 };
        model->mScene.mNodes.emplace_back().mMesh = mesh;
        model->mScene.mRoots = { 0 };
        model->mMin = { 0., 0., 0. };
        model->mMax = { 1., 1., 0. };
        // Two page instances can share immutable mesh data while keeping independent masks and hits.
        auto back = std::make_shared<SceneUtil::Placement>();
        auto front = std::make_shared<SceneUtil::Placement>();
        back->setStaticModel(model, true);
        front->setStaticModel(model, true);
        front->setPosition({ 0, 0, 2 });
        front->setNodeMask(2);
        std::array pages{ back, front };
        SceneUtil::PlacementSource selected;
        selected.setRoots(pages, 1);
        const glm::dvec3 start(.2, .2, 3.), end(.2, .2, -1.);
        const auto hitFraction = [&] {
            const auto hit = Render::pick(selected.sample({}), start, end);
            check(hit.has_value(), "Missing page hit");
            return hit->mFraction;
        };
        check(hitFraction() == .75, "Masked page branch picked");
        selected.setRoots(pages);
        const auto behind = back->pick(start, end, ~0u);
        check(hitFraction() == .25 && behind && behind->mFraction == .75,
            "Filtering a front instance must leave the next hit available");
        check(!front->pick(start, start, ~0u), "Zero length segment");
        const auto id = selected.sample({}).mNodes.back().mId;
        selected.setRoots(std::span(&front, 1));
        check(selected.sample({}).mNodes.back().mId == id && id, "Page move lost instance identity");
        front->setPosition({ 10, 0, 2 });
        check(!Render::pick(selected.sample({}), start, end), "Paged query used unselected branches");
        selected.setRoots({});
        check(selected.sample({}).mNodes.empty(), "Detached page retained in scene");

        auto placement = std::make_shared<SceneUtil::Placement>();
        placement->setStaticModel(model);
        placement->setScale({ 2, 3, 1 });
        placement->setPosition({ 10, 0, 1 });
        model->mNames.push_back("static");
        auto parent = std::make_shared<SceneUtil::Placement>();
        parent->addChild(placement);
        SceneUtil::PlacementSource placements;
        placements.setRoots(std::span(&parent, 1));
        const auto capture = placements.snapshot();
        check(capture.mInfo.back().mName == "static" && capture.mInfo.back().mVertices == 3,
            "Static placement missing from hierarchy dump");
        const auto extent = parent->bounds();
        check(placement->children().empty() && extent.xMax() == 12 && extent.yMax() == 3,
            "Native static placement must provide bounds without a duplicate model");
        const glm::dvec3 from(.2, .2, 3.), to(.2, .2, -1.);
        check(!parent->pick(from, to, ~0u), "Unexpected hit on distant static");
        parent->setPosition({ -10, 0, 0 });
        const auto moved = parent->pick(from, to, ~0u);
        check(moved && moved->mFraction == .5, "Incorrect nonuniform parent-space pick");
        placement->setNodeMask(2);
        check(!parent->pick(from, to, 1) && !parent->bounds(1).valid(), "Masked placement participated in query");
        check(placements.sample({}).mNodes.size() == 2, "Static grid asset rendered twice");
        placement->setStaticModel(model, true);
        const auto& visible = placements.sample({ 1, 0., 0., false });
        const auto modelId = visible.mNodes.back().mId;
        check(Render::pick(visible, from, to) && placements.source(2) == placement.get(), "Nested placement identity");
        bool cycle = false;
        try
        {
            placement->addChild(parent);
        }
        catch (const std::invalid_argument&)
        {
            cycle = true;
        }
        check(cycle, "Placement cycle accepted");
        parent->removeChild(placement);
        check(placements.sample({}).mNodes.size() == 1, "Removed projectile remained visible");
        parent->addChild(placement);
        check(placements.sample({}).mNodes.back().mId == modelId, "Reparented model lost identity");
    }

#ifdef NUMIDIUM_TEST_EDITOR
    void checkSharedState()
    {
        osg::ref_ptr<osg::Group> group = new osg::Group;
        for (int i = 0; i < 3; ++i)
        {
            osg::ref_ptr<osg::Group> child = new osg::Group;
            child->getOrCreateStateSet()->setDataVariance(i < 2 ? osg::Object::STATIC : osg::Object::DYNAMIC);
            group->addChild(child);
        }
        SceneUtil::SharedState shared;
        group->accept(shared);
        const auto* first = group->getChild(0)->getStateSet();
        check(first == group->getChild(1)->getStateSet() && first != group->getChild(2)->getStateSet(),
            "Sharing must preserve controller-owned state");
        group = nullptr;
        shared.prune();
        check(shared.getNumSharedStateSets() == 0, "Unused state was retained");
    }
#endif

    void checkImages()
    {
        Render::Image image(32, 16);
        for (int y = 0; y < image.mHeight; ++y)
            for (int x = 0; x < image.mWidth; ++x)
            {
                auto* p = image.mPixels.data() + 4 * (y * image.mWidth + x);
                p[x < 8 || x >= 24 ? 1 : (y < 8 ? 0 : 2)] = 255;
                p[3] = 255;
            }
        const auto cropped = Render::cropAndScale(image, 16, 16);
        check(cropped.mPixels[0] == 255 && cropped.mPixels[16 * 15 * 4 + 2] == 255, "Incorrect center crop");
        const auto half = Render::cropAndScale(image, 8, 8);
        check(half.mPixels[0] == 255 && half.mPixels[8 * 7 * 4 + 2] == 255, "Incorrect scaled crop");
        const auto jpg = Render::decodeJpeg(Render::encodeImage(cropped, "jpg"));
        check(jpg->mWidth == 16 && jpg->mHeight == 16 && jpg->mPixels[0] > 245
                && jpg->mPixels[16 * 15 * 4 + 2] > 245 && jpg->mPixels[3] == 255,
            "JPEG dimensions, orientation or channels changed");
        const auto tga = Render::encodeImage(cropped, "tga");
        check(tga.size() == 18 + 16 * 16 * 3 && tga[17] == 0x20 && static_cast<unsigned char>(tga[20]) == 255
                && static_cast<unsigned char>(tga[tga.size() - 3]) == 255,
            "Incorrect TGA pixel order");
        check(Render::decodeTrueColorTga(tga).mPixels == cropped.mPixels, "TGA row or channel order changed");
        std::vector<char> legacy(18, 0);
        legacy[2] = 10;
        legacy[12] = legacy[14] = 2;
        legacy[16] = 32;
        legacy.insert(legacy.end(), { '\x81', 1, 2, 3, 4, '\x81', 5, 6, 7, 8 });
        auto fog = Render::decodeTrueColorTga(legacy);
        check(fog.mPixels[3] == 8 && fog.mPixels[15] == 4, "Legacy TGA fog alpha or origin changed");
        const auto png = Render::encodeImage(cropped, "png");
        check(png.size() > 32 && std::string_view(png.data(), 8) == "\x89PNG\r\n\x1a\n", "Invalid PNG header");
        check(Render::decodePng(png).mPixels == cropped.mPixels, "PNG map row or channel order changed");
        bool rejected = false;
        try
        {
            Render::decodeJpeg(png);
        }
        catch (const std::runtime_error&)
        {
            rejected = true;
        }
        check(rejected, "Non-JPEG save preview accepted");
    }

    void checkFrameHistory()
    {
        Misc::FrameHistory stats;
        check(!stats.collectStats("engine"), "Unexpected profiling category");
        stats.collectStats("engine", true);
        check(stats.collectStats("engine"), "Profiling disabled");
        stats.setAttribute(4, "Frame duration", 1);
        stats.setAttribute(5, "Frame duration", 2);
        stats.setAttribute(4, "GPU draw time taken", 3);
        std::ostringstream report;
        stats.report(report, 4);
        check(report.str().find("GPU draw time taken 3") != std::string::npos, "Late GPU result lost");
        stats.setAttribute(36, "Frame duration", 4);
        stats.setAttribute(4, "Expired", 5);
        report.str("");
        stats.report(report, 4);
        check(report.str().empty(), "Expired frame still readable");
        stats.report(report, 36);
        check(report.str().find("Frame duration 4") != std::string::npos
                && report.str().find("GPU draw") == std::string::npos,
            "Measurements leaked across frames");
    }

    void checkMesh()
    {
        // The placement and actor paths compose rotations on opposite sides of the vector.
        const float angles[] = { 0.37f, -0.18f, 1.31f };
        const Misc::Vec3d point(3.0, 5.0, -2.0);
        const auto expected = Misc::Convert::makeRotation(angles) * point;
        const auto actual = Misc::Convert::placementRotation(angles) * Misc::Convert::toGlmDouble(point);
        check((Misc::Convert::fromGlm(actual) - expected).length() < 1e-8, "Placement axis order changed");

        Nif::NiTriShape shape;
        Nif::Testing::init(shape);
        check(Nif::describeMesh(shape).mPositions.size() == 0, "Missing geometry");
        Nif::NiTriShapeData data;
        shape.mData = &data;
        data.mVertices = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 } };
        data.mTriangles = { 0, 1, 2 };
        data.mNormals.assign(3, Misc::Vec3f(0, 0, 1));
        data.mColors.assign(3, Misc::Vec4f(1, 0, 0, 0.5f));
        data.mUVList = { { { 0, 0 }, { 1, 0 }, { 0, 1 } }, { { 1, 1 }, { 0, 1 }, { 1, 0 } } };
        const auto mesh = Nif::describeMesh(shape);
        check(mesh.mPositions.size() == 3 && mesh.mPrimitives.size() == 1, "Triangle data");
        check(mesh.mPrimitives.front().mIndices.data() == data.mTriangles.data(), "Indices must be borrowed");

#ifdef NUMIDIUM_TEST_EDITOR
        osg::ref_ptr<osg::Geometry> geometry = new osg::Geometry;
        SceneUtil::applyMesh(*geometry, mesh, std::array{ 1u, 7u });
        data.mVertices[1].x() = 5;
        data.mTriangles[1] = 0;
        check(static_cast<osg::Vec3Array*>(geometry->getVertexArray())->at(1).x() == 1, "Owned vertices");
        check(geometry->getPrimitiveSet(0)->index(1) == 1, "Owned indices");
        check(geometry->getNormalArray()->getNumElements() == 3
                && static_cast<osg::Vec4Array*>(geometry->getColorArray())->at(0).a() == 0.5f,
            "Normal and color streams");
        check(static_cast<osg::Vec2Array*>(geometry->getTexCoordArray(0))->at(0) == osg::Vec2f(1, 1)
                && static_cast<osg::Vec2Array*>(geometry->getTexCoordArray(1))->at(0) == osg::Vec2f(0, 0),
            "Texture stage selection and UV fallback");
#endif

        Nif::NiSkinInstance skin;
        Nif::Testing::init(skin);
        Nif::NiSkinPartition partitions;
        partitions.mPartitions.resize(1);
        partitions.mPartitions.front().mTrueTriangles = { 2, 0, 1 };
        partitions.mPartitions.front().mTrueStrips = { { 1, 2 }, { 2, 1, 0 } };
        skin.mPartitions = &partitions;
        shape.mSkin = &skin;
        const auto skinned = Nif::describeMesh(shape);
        check(skinned.mPrimitives.size() == 2 && skinned.mPrimitives[0].mIndices[0] == 2
                && skinned.mPrimitives[1].mTopology == Render::Topology::TriangleStrip,
            "Remapped skin partitions take priority and skip short strips");

        Nif::NiTriStrips strips;
        Nif::Testing::init(strips);
        Nif::NiTriStripsData stripData;
        strips.mData = &stripData;
        stripData.mVertices = data.mVertices;
        stripData.mStrips = { { 0, 1 } };
        check(Nif::describeMesh(strips).mPositions.size() == 0, "Empty strip mesh");
        stripData.mStrips.push_back({ 2, 1, 0 });
        check(Nif::describeMesh(strips).mPrimitives.at(0).mIndices[0] == 2, "Strip winding");

        Nif::NiLines lines;
        Nif::Testing::init(lines);
        lines.mRecordType = Nif::RC_NiLines;
        Nif::NiLinesData lineData;
        lineData.mVertices = data.mVertices;
        lineData.mLines = { 2, 1 };
        lines.mData = &lineData;
        check(Nif::describeMesh(lines).mPrimitives.at(0).mTopology == Render::Topology::Lines, "Line topology");
    }

    void checkStrands()
    {
        Render::Mesh mesh;
        mesh.mPositions = { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { 2, 2, 0 } };
        mesh.mIndices = { 0, 1, 2, 3, 3, 3 };
        const glm::vec3 smooth(.6f, 0, .8f);
        mesh.mNormals.assign(4, smooth);
        const auto original = mesh.mPositions;
        mesh.mPositions[2] = { 0, 0, 1 };
        Render::adjustMorphNormals(mesh, original);
        check(glm::length(mesh.mNormals[0] - glm::vec3(.6f, -.8f, 0)) < 1e-5f && mesh.mNormals[3] == smooth,
            "Bent hair lost authored smoothing or changed a degenerate normal");

        Render::Deformation expression;
        expression.mPositions = original;
        expression.updateNormals(mesh);
        check(glm::length(expression.mNormals[0] - smooth) < 1e-5f, "Expression normals did not follow the face");
        expression.mPositions = mesh.mPositions;
        expression.updateNormals(mesh);
        check(expression.mNormals == mesh.mNormals, "Expression normals accumulated across frames");

        Render::Texture height, layer;
        height.mWidth = layer.mWidth = 2;
        height.mHeight = layer.mHeight = 1;
        height.mPixels = { 64, 0, 0, 255, 128, 0, 0, 255 };
        layer.mPixels = { 0, 20, 0, 120, 0, 30, 0, 240 };
        const auto detail = Render::packStrandDetail(&height, &layer);
        check(detail->mMipOffsets == std::vector<unsigned>{ 8 } && detail->mPixels[8] == 96
                && detail->mPixels[9] == 25 && detail->mPixels[11] == 180 && layer.mPixels[0] == 0,
            "Strand maps lost coverage or modified the shared image");
        check(!Render::packStrandDetail(nullptr, nullptr)
                && Render::packStrandDetail(nullptr, &layer)->mPixels[0] == 128
                && Render::packStrandDetail(&height, nullptr)->mPixels[3] == 0,
            "Missing strand companions must have neutral defaults");

        Render::Surface ordinary, hair, resolved;
        hair.mStrands = std::make_shared<Render::StrandMaterial>();
        resolved.inherit(hair);
        check(!ordinary.mStrands && resolved.mStrands == hair.mStrands, "Strand shading must be opt-in");
    }

    void checkSurface()
    {
        Nif::NiMaterialProperty property;
        property.mDiffuse = { 0.5f, 0.25f, 1 };
        property.mAlpha = 0.125f;
        property.mEmissiveMult = 2;
        property.mGlossiness = 42;
#ifdef NUMIDIUM_TEST_EDITOR
        SceneUtil::Material material;
        SceneUtil::applyMaterial(material, Nif::describeMaterial(property));
        check(material.getDiffuse() == osg::Vec4f(0.5f, 0.25f, 1, 0.125f) && material.getShininess() == 42
                && material.getEmissiveMultiplier() == 2,
            "Material conversion");
#endif

        Nif::NiTexturingProperty textures;
        Nif::Testing::init(textures);
        textures.mTextures.resize(1);
        auto& slot = textures.mTextures.front();
        slot.mEnabled = true;
        slot.mSourceTexture = nullptr;
        check(!Nif::describeTexture(textures, 0), "Missing source");
        Nif::NiSourceTexture source;
        source.mExternal = 1;
        source.mFile = "textures/test.dds";
        slot.mSourceTexture = &source;
        slot.mClamp = 2;
        slot.mUVSet = 3;
        const auto external = Nif::describeTexture(textures, 0).value();
        check(external.mRole == Render::TextureRole::Diffuse
                && std::get<std::string_view>(external.mSource) == source.mFile && external.mWrapS && !external.mWrapT
                && external.mUVSet == 3,
            "External texture");
        source.mExternal = 0;
        Nif::NiPixelData pixels;
        pixels.mPixelFormat.mFormat = Nif::NiPixelFormat::Format::RGBA;
        pixels.mMipmaps.push_back({ 1, 1, 0 });
        pixels.mData = { 0, 1, 2, 255 };
        source.mData = &pixels;
        const auto embedded = Nif::describeTexture(textures, 0).value();
        const auto& image = std::get<Render::ImageView>(embedded.mSource);
        check(image.mFormat == Render::PixelFormat::RGBA && image.mLevels.size() == 1
                && image.mPixels.data() == pixels.mData.data(),
            "Embedded image");
#ifdef NUMIDIUM_TEST_EDITOR
        auto uploaded = SceneUtil::createImage(image, "pixel");
        check(uploaded && uploaded->s() == 1 && uploaded->data()[2] == 2, "Embedded RGBA upload");
        pixels.mMipmaps[0].mOffset = 1;
        const auto invalid = Nif::describeSource(source);
        check(!SceneUtil::createImage(std::get<Render::ImageView>(invalid), "pixel"), "Reject truncated image");
#endif
        slot.mEnabled = false;
        Nif::NiTimeController controller;
        textures.mController = &controller;
        const auto flip = Nif::describeTexture(textures, 0).value();
        check(std::holds_alternative<std::monostate>(flip.mSource) && flip.mUVSet == 0 && flip.mWrapS && flip.mWrapT,
            "Controller-only base texture");
    }

    void checkSceneFactory()
    {
        VFS::Manager vfs;
        ToUTF8::StatelessUtf8Encoder encoder(ToUTF8::WINDOWS_1252);
        Resource::ResourceSystem resources(&vfs, 1., &encoder);
        auto& scenes = *resources.getSceneManager();
        constexpr VFS::Path::NormalizedView missing("meshes/missing-test.nif");
        check(!scenes.checkLoaded(missing, 0.), "Unrequested scene was cached");
        auto source = scenes.getSceneModel(missing);
        auto first = scenes.getInstance(missing);
        auto second = scenes.getInstance(missing);
        check(source && !source->mScene.mNodes.empty() && source == scenes.getSceneModel(missing)
                && scenes.checkLoaded(missing, 1.),
            "Missing mesh must cache a reusable error marker");
        first->mScene.mNodes.front().mMask = 0;
        check(first != second && second->mScene.mNodes.front().mMask != 0 && source->mScene.mNodes.front().mMask != 0,
            "Scene instances shared mutable state");
        resources.clearCache();
        check(!resources.getEditorSceneManager() && !scenes.checkLoaded(missing, 2.) && !second->mScene.mNodes.empty(),
            "Client cache must be independent of the editor and live instances");
    }

    void checkDebugGeometry()
    {
        Render::DebugGeometry batch;
        SceneUtil::DebugDraw draw(batch, { 10, 20, 30 }, 2.f);
        draw.beginStrip();
        for (int i = 1; i <= 3; ++i)
            draw.vertex(float(i), 2.f, 3.f, 0x800000ffu);
        draw.end();
        check(batch.mLines.size() == 4 && batch.mLines[1].mPosition == batch.mLines[2].mPosition,
            "Line strip lost shared endpoint");
        check(batch.mLines[0].mPosition == glm::vec3(12, 26, 34)
                && batch.mLines[0].mColor == glm::vec4(1, 0, 0, 128.f / 255.f),
            "Recast position and color conversion");
        draw.begin(DU_DRAW_QUADS, 1.f);
        for (int i = 0; i < 5; ++i)
            draw.vertex(float(i), 0.f, 0.f, ~0u);
        draw.end();
        check(batch.mTriangles.size() == 6 && batch.mTriangles[3].mPosition == batch.mTriangles[0].mPosition
                && batch.mTriangles[5].mPosition.x == 16.f,
            "Debug quad triangulation or incomplete primitive");
        draw.begin(DU_DRAW_POINTS, 2.f);
        draw.vertex(0.f, 0.f, 0.f, ~0u);
        draw.end();
        check(batch.mLines.size() == 10 && batch.mLines.back().mPosition.z == 32.f, "Debug point marker");
    }

    void checkUiTextures()
    {
        Render::Texture image;
        image.mWidth = 3;
        image.mHeight = 1;
        image.mPixels = { 255, 0, 3, 128, 11, 12, 13, 14, 21, 22, 23, 24 };
        check(Render::unpackRgba(image) == image.mPixels, "Cursor RGBA order");
        image.mFormat = Render::TextureFormat::BC1Alpha;
        image.mPixels = { 0, 0, 0, 248, 0x34, 0, 0, 0 };
        const auto bc1 = Render::unpackRgba(image);
        check(bc1.size() == 12 && bc1[4] == 255 && bc1[7] == 255 && bc1[11] == 0, "BC1 transparent edge");
        image.mFormat = Render::TextureFormat::BC2;
        image.mPixels.insert(image.mPixels.begin(), 8, 0xa1);
        const auto bc2 = Render::unpackRgba(image);
        check(bc2[3] == 17 && bc2[7] == 170, "BC2 explicit alpha");
        image.mFormat = Render::TextureFormat::BC3;
        image.mPixels[0] = 255;
        image.mPixels[1] = 0;
        image.mPixels[2] = 0xc8;
        image.mPixels[3] = 0;
        const auto bc3 = Render::unpackRgba(image);
        check(bc3[3] == 255 && bc3[7] == 0 && bc3[11] == 182, "BC3 interpolated alpha");
        image.mPixels.pop_back();
        try
        {
            Render::unpackRgba(image);
        }
        catch (const std::runtime_error&)
        {
            return;
        }
        throw std::runtime_error("Accepted truncated cursor texture");
    }

    void checkRotation()
    {
        const Misc::Vec3d x(1, 0, 0), y(0, 1, 0), z(0, 0, 1);
        const Misc::Rotation rotation
            = Misc::Rotation((std::numbers::pi * .5), z) * Misc::Rotation((std::numbers::pi * .5), x);
        check((rotation * x - z).length() < 1e-10, "Gameplay rotation order");
        check((rotation.inverse() * z - x).length() < 1e-10, "Inverse rotation");
        check((Misc::Rotation::between(y, -y) * y + y).length() < 1e-10, "Antiparallel direction");
        const auto pose = rotation.pose({ 3, 4, 5 });
        check(glm::length(glm::dvec3(pose * glm::dvec4(1, 0, 0, 1)) - glm::dvec3(3, 4, 6)) < 1e-10, "Navigation pose");
        const ESM::Quaternion saved(rotation);
        const Misc::Rotation restored = saved;
        check(std::abs(saved.mValues[0] - rotation.w()) < 1e-6 && (restored * x - z).length() < 1e-6,
            "Saved projectile orientation");
    }

    void checkPointLights()
    {
        Render::VisibleLights lights;
        lights.begin({ 1, 100, .5f }, 1, -1, 0, 0, 200);
        for (int i = 0; i < 150; ++i)
            lights.add({ 500, 0, -10 }, 1, { 1, 1, 1 });
        lights.add({ 0, 0, 10 }, 1, { 1, 1, 1 });
        lights.add({ 0, 0, -100 }, 2, { 1, 1, 1 });
        lights.add({ 0, 0, -75 }, 10, { -1, 1, 0 });
        const auto visible = lights.select(128, 16);
        check(visible.size() == 1 && visible.front().mColor == glm::vec3(-.5f, .5f, 0),
            "Frustum culling and signed distance fade must precede the light limit");
        Render::LightOverrides rules;
        auto& spot = rules.mModels["l/lamp.nif"];
        spot.mDirection = { 0, 0, -1 };
        rules.mRecords["exception"] = {};
        check(rules.find("Meshes\\L\\Lamp.nif", "normal") == &spot && rules.find("other", "unknown") == nullptr,
            "Spotlight model keys must use normalized mesh paths");
        check(!rules.find("l/lamp.nif", "Exception")->spot(), "A record can opt out of a model spotlight");
        lights.add({ 0, 0, -1 }, 4, { 0, 0, 1 }, &spot, { 1, 0, 0 });
        const auto& first = lights.select(128, 1).front();
        check(first.mColor.b == 1, "Nearby effect light starved by earlier lights");
        check(first.mSpot == &spot && first.mDirection == glm::vec3(1, 0, 0), "Sorting must preserve the cone");
        check(lights.select(1, 16).size() == 1, "Forward light capacity exceeded");
        lights.begin({ 2, 0, 1 }, 1, 1, 0, 0, 500);
        lights.add({ 0, 0, -250 }, 10, { 1, 1, 1 });
        lights.add({ 0, 0, -550 }, 10, { 1, 1, 1 });
        const auto scaled = lights.select(2, 16);
        check(scaled.size() == 1 && scaled[0].mRadius == 20 && scaled[0].mColor.x == .5f,
            "Light cutoff must preserve near-source brightness and respect the far plane");

        using Grid = Render::LightGrid;
        Grid grid;
        std::vector<Render::ViewLight> fixtures(Grid::capacity, { { -80, 50, -100 }, 2, {} });
        fixtures[31] = { { 0, 0, 0 }, 32, {} };
        fixtures[32] = { { 0, 0, -64 }, 4, {} };
        fixtures.back() = { { 80, -50, -100 }, 2, {} };
        grid.build(fixtures, 1, -1);
        const auto cell = [&](int x, int y, float depth) {
            return grid.mCells[(Grid::slice(depth) * Grid::height + y) * Grid::width + x];
        };
        check(cell(0, 0, 1)[0] == 0x80000000u && cell(9, 5, 31)[0] == 0x80000000u,
            "A light crossing the eye plane must reach all near corners");
        check(cell(4, 2, 62)[1] == 1 && cell(5, 3, 66)[1] == 1,
            "A sphere crossing three cluster boundaries lost coverage");
        check(cell(9, 4, 100)[3] == 0x80000000u && cell(1, 1, 100)[3] == 0x7fffffffu,
            "Signed projection or high light indices assigned the wrong cluster");
        grid.build({}, 1, -1);
        check(cell(9, 4, 100)[3] == 0, "Removed light left a stale cluster bit");

        Render::Light source{};
        check(Render::LightAnimation(source, 0).sample(1.) == 1, "Steady light lost intensity");
        check(Render::LightAnimation(source, 0).displacement(2., 8) == glm::dvec3(0), "Steady light moved");
        source.mFlicker = true;
        Render::LightAnimation flicker(source, 42);
        const auto offset = flicker.displacement(2., 8);
        check(offset != flicker.displacement(3., 8) && glm::length(offset) <= 8
                && flicker.displacement(2., 0) == glm::dvec3(0),
            "Flicker must stay within its configured displacement");
        source.mFlicker = false;
        source.mPulse = true;
        Render::LightAnimation animation(source, 42);
        const float initial = animation.sample(1.);
        const float dim = animation.sample(1.1);
        check(dim < initial && animation.sample(1.1) == dim, "Paused light advanced its pulse");
    }

    void checkLightsAndCamera()
    {
        ESM::Light oldLight{};
        ESM4::Light newLight{};
        oldLight.mData.mColor = newLight.mData.colour = 0xff8000;
        oldLight.mData.mRadius = newLight.mData.radius = 240;
        oldLight.mData.mFlags = ESM::Light::Pulse | ESM::Light::Negative;
        newLight.mData.flags = ESM4::Light::Pulse | ESM4::Light::Negative;
        const SceneUtil::LightCommon first(oldLight);
        const SceneUtil::LightCommon second(newLight);
        check(first.mColor == Render::Color{ 0, 128 / 255.f, 1, 1 } && first.mColor == second.mColor
                && second.mRadius == 240 && first.mNegative && second.mPulse && !second.mFlicker,
            "TES3 and TES4 point lights");

        const Render::CameraView view{ { 100000.5, 2, 3 }, { 0, 1, 0 }, { 0, 0, 1 } };
        const Render::Perspective projection{ 70, 2, 5000, 1280, 720, { 10, -5 } };
        const auto matrix = SceneUtil::viewMatrix(view);
        const auto perspective = SceneUtil::projectionMatrix(projection);
        const auto pixel = SceneUtil::viewportPointFromWorld(matrix, perspective, { 100000.5, 102, 3 });
        check(pixel && std::abs(pixel->x * 1280 - 650) < 1e-6 && std::abs(pixel->y * 720 - 365) < 1e-6,
            "Offset projection at large coordinates");
        const auto point = SceneUtil::worldPointFromViewport(matrix, perspective, pixel->x, pixel->y, 100);
        check(point && glm::length(*point - glm::dvec3(100000.5, 102, 3)) < 1e-6, "Camera projection round trip");
        check(!SceneUtil::worldPointFromViewport(matrix, glm::dmat4(0), 0.5, 0.5), "Reject singular projection");
    }

    // Optional, read-only smoke test for an installed mesh archive. No graphics context or asset extraction.
    void checkArchive(const char* archive, std::string_view prefix, const char* textureArchive)
    {
        VFS::Manager vfs;
        if (textureArchive)
            vfs.addArchive(VFS::makeBsaArchive(textureArchive, nullptr));
        vfs.addArchive(VFS::makeBsaArchive(archive, nullptr));
        vfs.buildIndex();
        Resource::ImageManager images(&vfs, 0);
        Resource::KeyframeManager keyframes(&vfs, 0, nullptr);
        size_t native = 0, animated = 0, clips = 0, tracks = 0, trees = 0, skins = 0, faces = 0, skeletons = 0;
        std::size_t files = 0;
        std::size_t meshes = 0;
        std::size_t primitives = 0;
        std::size_t textures = 0;
        std::size_t materials = 0;
        for (const auto& path : vfs.getRecursiveDirectoryIterator(prefix))
        {
            if (path.value().ends_with(".spt"))
            {
                auto model = Resource::buildSceneModel(Spt::parse(vfs.get(path), path.value()), path, images);
                check(model && model->mBillboard && model->mScene.mNodes.size() == 1, "Missing native tree card");
                const auto& card = model->mScene.mNodes.front();
                check(card.mMesh && card.mMesh->mAxes.size() == 4 && card.mMesh->mIndices.size() == 6 && card.mSurface
                        && card.mSurface->mTest == 6 && card.mSurface->mBase,
                    "Invalid native tree geometry or surface");
                ++trees;
                continue;
            }
            if (path.value().ends_with(".kf"))
            {
                // Sequence files and stream helpers have different animation layouts.
                auto file = std::make_shared<Nif::NIFFile>(path);
                Nif::Reader(*file, nullptr).parse(vfs.get(path));
                if (std::ranges::any_of(file->mRoots, [](const Nif::Record* root) {
                        return root && root->mRecordType == Nif::RC_NiControllerSequence;
                    }))
                {
                    Nif::ActorClip clip;
                    clip.load(std::move(file));
                    if (!clip.mTracks.empty())
                        ++clips;
                    for (const auto& entry : clip.mTracks)
                    {
                        for (float fraction : { 0.f, .75f, .25f })
                        {
                            auto pose = clip.sample(entry.second, clip.mDuration * fraction, glm::mat4(1.f));
                            for (int i = 0; i < 4; ++i)
                                check(std::isfinite(glm::length(pose[i])), "Invalid sequence transform");
                        }
                        ++tracks;
                    }
                    continue;
                }
                const auto keys = keyframes.get(path);
                if (!keys->mTracks.empty())
                    ++clips;
                for (const auto& entry : keys->mTracks)
                {
                    auto cursor = entry.second;
                    for (const float time : { 0.f, 1.f, 0.5f })
                    {
                        glm::dvec3 scale(1.);
                        const auto sample = cursor.sample(time, scale);
                        check(!sample.mTranslation || std::isfinite(glm::length(*sample.mTranslation)),
                            "Invalid clip translation");
                        check(!sample.mRotation || std::isfinite(glm::length(*sample.mRotation)),
                            "Invalid clip rotation");
                        check(!sample.mScale || std::isfinite(*sample.mScale), "Invalid clip scale");
                    }
                    ++tracks;
                }
                if (clips % 32 == 0)
                    keyframes.clearCache();
                continue;
            }
            if (!path.value().ends_with(".nif"))
                continue;
            auto data = std::make_shared<Nif::NIFFile>(path);
            auto& file = *data;
            Nif::Reader(file, nullptr).parse(vfs.get(path));
            if (auto model = Resource::buildSceneModel(Nif::NIFFilePtr(data), path, images))
            {
                native += model->mHasGeometry;
                skeletons += !model->mHasGeometry;
                if (model->mSkinned || model->animated())
                {
                    auto copy = model->instantiate();
                    SceneUtil::ActorBindings actor(copy);
                    actor.finishPose(.25, .125f);
                    actor.finishPose(.5, .25f);
                    check(actor.presentation()->mScene.mNodes.size() == copy->mScene.mNodes.size(),
                        "Incomplete presentation");
                    copy->updateBounds();
                    check(std::isfinite(glm::length(copy->mMax - copy->mMin)), "Non-finite native actor bounds");
                    skins += model->mSkinned;
                    faces += !model->mMorphs.empty();
                }
                if (!model->mTracks.empty())
                {
                    ++animated;
                    SceneUtil::ActorBindings instance(model->instantiate());
                    for (const auto& track : model->mTracks)
                        check(instance.scene().contains(instance.order()[track.mIndex]), "Invalid native track index");
                }
            }
            else
                std::cout << "Unconverted " << path.value() << '\n';
            if (files % 256 == 0)
                images.clearCache();
            ++files;
            for (const auto& record : file.mRecords)
            {
                if (const auto* surface = dynamic_cast<const Nif::NiMaterialProperty*>(record.get()))
                {
#ifdef NUMIDIUM_TEST_EDITOR
                    SceneUtil::Material target;
                    SceneUtil::applyMaterial(target, Nif::describeMaterial(*surface));
#endif
                    ++materials;
                    continue;
                }
                if (const auto* property = dynamic_cast<const Nif::NiTexturingProperty*>(record.get()))
                {
                    for (std::size_t stage = 0; stage < property->mTextures.size(); ++stage)
                    {
                        const auto binding = Nif::describeTexture(*property, stage);
                        if (!binding)
                            continue;
#ifdef NUMIDIUM_TEST_EDITOR
                        if (const auto* image = std::get_if<Render::ImageView>(&binding->mSource))
                            SceneUtil::createImage(*image, path.value());
#endif
                        ++textures;
                    }
                    continue;
                }
                const auto* shape = dynamic_cast<const Nif::NiGeometry*>(record.get());
                if (!shape)
                    continue;
                const auto mesh = Nif::describeMesh(*shape);
                if (mesh.mPrimitives.empty())
                    continue;
                ++meshes;
#ifdef NUMIDIUM_TEST_EDITOR
                osg::ref_ptr<osg::Geometry> target = new osg::Geometry;
                SceneUtil::applyMesh(*target, mesh, {});
                check(target->getNumPrimitiveSets() == mesh.mPrimitives.size(), "Missing primitive");
#endif
                primitives += mesh.mPrimitives.size();
            }
        }
        std::cout << skins << " skinned, " << faces << " morphed, " << skeletons << " transform-only, " << trees
                  << " billboards, " << clips << " keyframe files with " << tracks << " sampled tracks, " << native
                  << " native models, " << animated << " with transform tracks, " << files << " files, " << meshes
                  << " meshes, " << primitives << " primitive sets, " << materials << " materials, " << textures
                  << " texture bindings\n";
        check(meshes > 0, "No supported meshes found");
    }
}

int main(int argc, char** argv)
{
    try
    {
        checkVectorSettings();
        checkImages();
        checkCollada();
        checkSceneControllers();
        checkNativeParts();
        checkTerrainTopology();
        checkPlacements();
        checkFrameLoop();
        checkActorScene();
        checkRig();
#ifdef NUMIDIUM_TEST_EDITOR
        checkSkinBinding();
        checkFaceBinding();
        checkSharedState();
#endif
        checkFrameHistory();
        checkMesh();
        checkSurface();
        checkStrands();
        checkSceneFactory();
        checkRotation();
        checkDebugGeometry();
        checkUiTextures();
        checkPointLights();
        checkLightsAndCamera();
        if (argc == 2)
            checkMarkers(argv[1]);
        if (argc == 3 || argc == 4)
            checkArchive(argv[1], argv[2], argc == 4 ? argv[3] : nullptr);
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
