#include "objects.hpp"
#include <components/misc/vector.hpp>

#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/sceneutil/placement.hpp>
#include <components/sceneutil/unrefqueue.hpp>

#include "../mwworld/cellstore.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/ptr.hpp"

#include "animation.hpp"
#include "creatureanimation.hpp"
#include "esm4npcanimation.hpp"
#include "npcanimation.hpp"
#include "vismask.hpp"
#include "worldscene.hpp"

namespace MWRender
{

    Objects::Objects(Resource::ResourceSystem* resourceSystem, SceneUtil::UnrefQueue& unrefQueue)
        : mResourceSystem(resourceSystem)
        , mUnrefQueue(unrefQueue)
    {
    }

    void Objects::setWorldScene(std::unique_ptr<WorldScene> scene)
    {
        mWorldScene = std::move(scene);
    }

    Objects::~Objects()
    {
        mObjects.clear();
    }

    void Objects::insertBegin(const MWWorld::Ptr& ptr)
    {
        assert(mObjects.find(ptr.mRef) == mObjects.end());

        auto insert = std::make_shared<SceneUtil::Placement>();
        const float* f = ptr.getRefData().getPosition().pos;

        insert->setPosition(Misc::Vec3f(f[0], f[1], f[2]));

        const float scale = ptr.getCellRef().getScale();
        Misc::Vec3f scaleVec(scale, scale, scale);
        ptr.getClass().adjustScale(ptr, scaleVec, true);
        insert->setScale(scaleVec);

        ptr.getRefData().setBaseNode(std::move(insert));
    }

    void Objects::insertModel(const MWWorld::Ptr& ptr, const std::string& mesh, bool allowLight)
    {
        insertBegin(ptr);
        ptr.getRefData().getBaseNode()->setNodeMask(Mask_Object);
        bool animated = ptr.getClass().useAnim();
        std::string animationMesh = mesh;
        if (animated && !mesh.empty())
        {
            animationMesh = Misc::ResourceHelpers::correctActorModelPath(
                VFS::Path::toNormalized(mesh), mResourceSystem->getVFS());
            if (animationMesh == mesh && Misc::StringUtils::ciEndsWith(animationMesh, ".nif"))
                animated = false;
        }

        if (mWorldScene)
            mWorldScene->insert(ptr, mesh, animated, allowLight);
        if (ptr.getRefData().getBaseNode()->staticModel())
            animationMesh.clear();
        mObjects.emplace(ptr.mRef,
            std::make_unique<ObjectAnimation>(
                ptr, animationMesh, mResourceSystem, animated, allowLight, mWorldScene != nullptr));
    }

    void Objects::insertCreature(const MWWorld::Ptr& ptr, const std::string& mesh, bool weaponsShields)
    {
        insertBegin(ptr);
        ptr.getRefData().getBaseNode()->setNodeMask(Mask_Actor);

        bool animated = true;
        std::string animationMesh
            = Misc::ResourceHelpers::correctActorModelPath(VFS::Path::toNormalized(mesh), mResourceSystem->getVFS());
        if (animationMesh == mesh && Misc::StringUtils::ciEndsWith(animationMesh, ".nif"))
            animated = false;

        // CreatureAnimation
        std::unique_ptr<ActorAnimation> anim;

        if (weaponsShields)
            anim = std::make_unique<CreatureWeaponAnimation>(ptr, animationMesh, mResourceSystem, animated);
        else
            anim = std::make_unique<CreatureAnimation>(ptr, animationMesh, mResourceSystem, animated);

        ActorAnimation* listener = anim.get();
        if (mObjects.emplace(ptr.mRef, std::move(anim)).second)
            ptr.getClass().getContainerStore(ptr).setContListener(listener);
        if (mWorldScene)
            mWorldScene->insertActor(ptr);
    }

    void Objects::updatePoses(double time, unsigned frame)
    {
        for (const auto& [ref, animation] : mObjects)
            if (animation)
                animation->updatePose(time, frame);
    }

    void Objects::insertNPC(const MWWorld::Ptr& ptr)
    {
        insertBegin(ptr);
        ptr.getRefData().getBaseNode()->setNodeMask(Mask_Actor);

        if (ptr.getType() == ESM::REC_NPC_4)
        {
            mObjects.emplace(
                ptr.mRef, std::make_unique<ESM4NpcAnimation>(ptr, ptr.getRefData().placement(), mResourceSystem));
        }
        else
        {
            auto anim = std::make_unique<NpcAnimation>(ptr, ptr.getRefData().placement(), mResourceSystem, false,
                NpcAnimation::VM_Normal, mWorldScene && ptr.getCell()->isExterior());

            NpcAnimation* listener = anim.get();
            if (mObjects.emplace(ptr.mRef, std::move(anim)).second)
            {
                ptr.getClass().getInventoryStore(ptr).setInvListener(listener);
                ptr.getClass().getInventoryStore(ptr).setContListener(listener);
            }
        }
        if (mWorldScene)
            mWorldScene->insertActor(ptr);
    }

    bool Objects::removeObject(const MWWorld::Ptr& ptr)
    {
        if (!ptr.getRefData().getBaseNode())
            return true;

        const auto iter = mObjects.find(ptr.mRef);
        if (iter != mObjects.end())
        {
            iter->second->removeFromScene();
            mUnrefQueue.push(std::move(iter->second));
            mObjects.erase(iter);
            if (mWorldScene)
                mWorldScene->remove(ptr);

            if (ptr.getClass().isActor())
            {
                if (ptr.getClass().hasInventoryStore(ptr))
                    ptr.getClass().getInventoryStore(ptr).setInvListener(nullptr);

                ptr.getClass().getContainerStore(ptr).setContListener(nullptr);
            }

            ptr.getRefData().setBaseNode(nullptr);
            return true;
        }
        return false;
    }

    void Objects::removeCell(const MWWorld::CellStore* store)
    {
        if (mWorldScene)
            mWorldScene->removeCell(store);
        for (PtrAnimationMap::iterator iter = mObjects.begin(); iter != mObjects.end();)
        {
            MWWorld::Ptr ptr = iter->second->getPtr();
            if (ptr.getCell() == store)
            {
                if (ptr.getClass().isActor() && ptr.getRefData().getCustomData())
                {
                    if (ptr.getClass().hasInventoryStore(ptr))
                        ptr.getClass().getInventoryStore(ptr).setInvListener(nullptr);
                    ptr.getClass().getContainerStore(ptr).setContListener(nullptr);
                }

                iter->second->removeFromScene();
                mUnrefQueue.push(std::move(iter->second));
                iter = mObjects.erase(iter);
            }
            else
                ++iter;
        }

    }
    void Objects::updatePtr(const MWWorld::Ptr& old, const MWWorld::Ptr& cur)
    {
        if (!cur.getRefData().getBaseNode())
            return;
        if (mWorldScene)
            mWorldScene->move(old, cur);
        auto entry = mObjects.extract(old.mRef);
        if (!entry.empty())
        {
            entry.key() = cur.mRef;
            entry.mapped()->updatePtr(cur);
            mObjects.insert(std::move(entry));
        }
    }

    void Objects::visit(const std::function<void(const MWWorld::Ptr&)>& visitor) const
    {
        for (const auto& [key, animation] : mObjects)
            visitor(animation->getPtr());
    }

    Animation* Objects::getAnimation(const MWWorld::Ptr& ptr)
    {
        PtrAnimationMap::const_iterator iter = mObjects.find(ptr.mRef);
        if (iter != mObjects.end())
            return iter->second.get();

        return nullptr;
    }

    const Animation* Objects::getAnimation(const MWWorld::ConstPtr& ptr) const
    {
        PtrAnimationMap::const_iterator iter = mObjects.find(ptr.mRef);
        if (iter != mObjects.end())
            return iter->second.get();

        return nullptr;
    }

}
