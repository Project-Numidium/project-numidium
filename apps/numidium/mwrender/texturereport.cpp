#include "texturereport.hpp"

#include <array>
#include <ostream>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <components/esm3/loadarmo.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>
#include <components/resource/scenemodel.hpp>
#include <components/sceneutil/positionattitudetransform.hpp>
#include <components/sceneutil/util.hpp>
#include <components/vfs/manager.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"

#include "../mwworld/ptr.hpp"

#include "npcanimation.hpp"

namespace MWRender
{
    namespace
    {
        // Matches ESM::PartReferenceType order
        constexpr std::array<std::string_view, ESM::PRT_Count> sPartNames = { "Head", "Hair", "Neck", "Cuirass",
            "Groin", "Skirt", "Right Hand", "Left Hand", "Right Wrist", "Left Wrist", "Shield", "Right Forearm",
            "Left Forearm", "Right Upperarm", "Left Upperarm", "Right Foot", "Left Foot", "Right Ankle", "Left Ankle",
            "Right Knee", "Left Knee", "Right Leg", "Left Leg", "Right Pauldron", "Left Pauldron", "Weapon", "Tail" };

        std::vector<std::pair<std::string, std::string>> textures(const Render::StaticModel* model)
        {
            std::vector<std::pair<std::string, std::string>> result;
            if (model)
                for (const auto& node : model->mScene.mNodes)
                {
                    if (!node.mSurface)
                        continue;
                    const auto add = [&](const char* type, const Render::TexturePtr& image) {
                        if (image)
                            result.emplace_back(type, image->mName);
                    };
                    add("diffuseMap", node.mSurface->mBase);
                    add("normalMap", node.mSurface->mNormal);
                    add("glowMap", node.mSurface->mGlow);
                    add("envMap", node.mSurface->mEnvironment);
                }
            return result;
        }

        void printTextures(std::ostream& msg, const ModelTextures& visitor, const VFS::Manager& vfs)
        {
            std::string lastTextureSrc;
            for (const auto& [textureName, fileName] : visitor.mTextures)
            {
                std::string textureSrc;
                if (!fileName.empty())
                    textureSrc = vfs.getArchive(fileName);

                if (lastTextureSrc.empty() || textureSrc != lastTextureSrc)
                {
                    lastTextureSrc = std::move(textureSrc);
                    if (lastTextureSrc.empty())
                        lastTextureSrc = "[No Source]";

                    msg << "  " << lastTextureSrc << std::endl;
                }
                msg << "    ";
                msg << (textureName.empty() ? "[Anonymous]: " : textureName) << ": ";
                msg << (fileName.empty() ? "[No File]" : fileName) << std::endl;
            }
        }
    }

    std::vector<ModelTextures> getModelTextures(const MWWorld::Ptr& ptr, const VFS::Path::Normalized& model)
    {
        std::vector<ModelTextures> parts;
        const auto* animation = MWBase::Environment::get().getWorld()->getAnimation(ptr);
        const auto* npcAnimation = dynamic_cast<const MWRender::NpcAnimation*>(animation);
        const Render::StaticModel* source = animation ? animation->sceneModel() : nullptr;
        if (auto* base = ptr.getRefData().getBaseNode(); !source && base)
            source = base->staticModel();
        auto actual = textures(source);
        const bool fromTemplate = actual.empty() && !npcAnimation && !model.empty();
        if (fromTemplate)
            actual = textures(
                MWBase::Environment::get().getResourceSystem()->getSceneManager()->getSceneModel(model).get());
        parts.push_back({ {}, model, std::move(actual), fromTemplate });
        for (int type = 0; npcAnimation && type < ESM::PRT_Count; ++type)
        {
            const auto* part = npcAnimation->getPart(static_cast<ESM::PartReferenceType>(type));
            if (!part)
                continue;
            parts.push_back({ sPartNames[type], part->getModel(), textures(part->sceneModel()) });
        }
        return parts;
    }

    void reportTextures(std::ostream& msg, const MWWorld::Ptr& ptr, const VFS::Path::Normalized& model)
    {
        const auto* vfs = MWBase::Environment::get().getResourceSystem()->getVFS();
        for (const auto& part : getModelTextures(ptr, model))
        {
            if (part.mPart.empty())
            {
                msg << "Bound textures: ";
                if (part.mFromTemplate)
                    msg << "[None]\nModel textures: ";
                msg << (part.mTextures.empty() ? "[None]\n" : "\n");
            }
            else
            {
                msg << part.mPart << " part: " << part.mModel.value() << std::endl;
                if (const auto source = vfs->getArchive(part.mModel); !source.empty())
                    msg << "(" << source << ")" << std::endl;
            }
            printTextures(msg, part, *vfs);
        }
    }
}
