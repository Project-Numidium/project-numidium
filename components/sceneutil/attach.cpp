#include "attach.hpp"

#include <stdexcept>

#include <osg/Group>
#include <osg/MatrixTransform>

#include <components/misc/convert.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/sceneutil/skeleton.hpp>

#include "actorbindings.hpp"
#include "templateref.hpp"

namespace SceneUtil
{

    namespace
    {

        void mergeUserData(const osg::UserDataContainer* source, osg::Object* target)
        {
            if (!source)
                return;

            if (!target->getUserDataContainer())
                target->setUserDataContainer(osg::clone(source, osg::CopyOp::SHALLOW_COPY));
            else
            {
                for (unsigned int i = 0; i < source->getNumUserObjects(); ++i)
                    target->getUserDataContainer()->addUserObject(
                        osg::clone(source->getUserObject(i), osg::CopyOp::SHALLOW_COPY));
            }
        }
    }

    osg::ref_ptr<osg::Node> attach(osg::ref_ptr<const osg::Node> toAttach, osg::Node* master, std::string_view filter,
        osg::Group* attachNode, Resource::SceneManager* sceneManager, const osg::Quat* attitude)
    {
        if (dynamic_cast<const SceneUtil::Skeleton*>(toAttach.get()))
        {
            osg::ref_ptr<osg::Group> handle = new osg::Group;

            for (const auto* part : selectSkins(*toAttach, filter))
                handle->addChild(sceneManager->getInstance(part));
            // add a ref to the original template to hint to the cache that it is still being used and should be kept in
            // cache.
            SceneUtil::addTemplateRef(*handle, toAttach.get());

            if (handle->getNumChildren() == 1)
            {
                osg::ref_ptr<osg::Node> newHandle = handle->getChild(0);
                handle->removeChild(newHandle);
                master->asGroup()->addChild(newHandle);
                mergeUserData(toAttach->getUserDataContainer(), newHandle);
                return newHandle;
            }
            else
            {
                master->asGroup()->addChild(handle);
                mergeUserData(toAttach->getUserDataContainer(), handle);
                return handle;
            }
        }
        else
        {
            osg::ref_ptr<osg::Node> clonedToAttach = sceneManager->getInstance(toAttach);

            glm::vec3 translation(0.f);
            osg::ref_ptr<osg::Group> offset = findGroup(*clonedToAttach, "BoneOffset");
            if (offset)
            {
                auto* boneOffset = dynamic_cast<osg::MatrixTransform*>(offset.get());
                if (!boneOffset)
                    throw std::runtime_error("BoneOffset must be a MatrixTransform");

                translation = Misc::Convert::toGlm(osg::Vec3f(boneOffset->getMatrix().getTrans()));

                // Now that we used it, get rid of the redundant node.
                if (boneOffset->getNumChildren() == 0 && boneOffset->getNumParents() == 1)
                    boneOffset->getParent(0)->removeChild(boneOffset);
            }

            const bool mirrored = attachNode->getName().find("Left") != std::string::npos;
            if (offset || mirrored || attitude)
            {
                const auto rotation = attitude ? Misc::Convert::toGlm(*attitude) : glm::quat(1.f, 0.f, 0.f, 0.f);
                const auto local = Render::attachmentOffset(translation, rotation, mirrored);
                osg::ref_ptr<osg::MatrixTransform> handle = new osg::MatrixTransform(Misc::Convert::toOsg(local));
                handle->addChild(clonedToAttach);
                clonedToAttach = handle;
            }
            attachNode->addChild(clonedToAttach);
            return clonedToAttach;
        }
    }
}
