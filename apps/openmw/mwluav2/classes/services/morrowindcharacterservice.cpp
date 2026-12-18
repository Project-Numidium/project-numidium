#include "morrowindcharacterservice.hpp"
#include "characterreview.hpp"
#include <components/luav2/runtime.hpp>

#include "../widget.hpp"
#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwmechanics/magiceffects.hpp"
#include "../../../mwrender/characterpreview.hpp"
#include "../../../mwrender/renderingmanager.hpp"
#include "../../../mwworld/esmstore.hpp"

#include <MyGUI_ITexture.h>
#include <components/esm/attr.hpp>
#include <components/esm3/loadbody.hpp>
#include <components/esm3/loadbsgn.hpp>
#include <components/esm3/loadclas.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/esm3/loadrace.hpp>
#include <components/esm3/loadskil.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/misc/strings/algorithm.hpp>
#include <components/resource/resourcesystem.hpp>

#include <cmath>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int getRaces(lua_State* lua);
        int getBirthSigns(lua_State* lua);
        int getCharacterReview(lua_State* lua);
        int getCustomClass(lua_State* lua);
        int getAttributes(lua_State* lua);
        int getSkills(lua_State* lua);
        int getAppearance(lua_State* lua);
        int createHeadPreview(lua_State* lua);
        int setAppearance(lua_State* lua);
        int setAngle(lua_State* lua);
        int destroy(lua_State* lua);
        constexpr char previewType[] = "LuaV2.HeadPreview";
    }

    void registerMorrowindCharacterService(
        lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen, Runtime& scope)
    {
        if (luaL_newmetatable(lua, previewType))
        {
            lua_pushvalue(lua, -1);
            lua_setfield(lua, -2, "__index");
            setFunction<setAppearance>(lua, "SetAppearance");
            setFunction<setAngle>(lua, "SetAngle");
            setFunction<destroy>(lua, "Destroy");
            lua_pushboolean(lua, false);
            lua_setfield(lua, -2, "__metatable");
            lua_setreadonly(lua, -1, true);
        }
        lua_pop(lua, 1);
        lua_newtable(lua);
        lua_pushlightuserdata(lua, &scope);
        setFunction<getCharacterReview>(lua, "GetCharacterReview", 1);
        lua_pushlightuserdata(lua, &scope);
        setFunction<getCustomClass>(lua, "GetCustomClass", 1);
        setFunction<getRaces>(lua, "GetRaces");
        setFunction<getBirthSigns>(lua, "GetBirthSigns");
        setFunction<getAttributes>(lua, "GetAttributes");
        setFunction<getSkills>(lua, "GetSkills");
        setFunction<getAppearance>(lua, "GetAppearance");
        pushUserdata(lua, screenType, screen);
        setFunction<createHeadPreview>(lua, "CreateHeadPreview", 1);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "MorrowindCharacterService");
    }

    bool isValidAppearance(const ESM::NPC& npc)
    {
        const auto& store = *MWBase::Environment::get().getESMStore();
        const auto validPart = [&](const ESM::RefId& id, ESM::BodyPart::MeshPart kind) {
            const auto* part = store.get<ESM::BodyPart>().search(id);
            return part && part->mRace == npc.mRace && part->mData.mPart == kind
                && bool(part->mData.mFlags & ESM::BodyPart::BPF_Female) != npc.isMale()
                && ESM::isPlayableAppearancePart(*part);
        };
        const auto* race = store.get<ESM::Race>().search(npc.mRace);
        return race && (race->mData.mFlags & ESM::Race::Playable) && validPart(npc.mHead, ESM::BodyPart::MP_Head)
            && (npc.mHair.empty() || validPart(npc.mHair, ESM::BodyPart::MP_Hair));
    }

    namespace
    {
        struct HeadPreview final : LiveImage
        {
            std::unique_ptr<MWRender::RaceSelectionPreview> mScene;
            float mAngle = 0;

            void prepare() override
            {
                if (mScene)
                    MWBase::Environment::get().getWorld()->getRenderingManager()->updatePreview(*mScene);
            }

            void tick(double) override {}
            void destroy() override
            {
                mTexture.reset();
                mScene.reset();
                mSize = { 0, 0 };
            }
        };

        using Handle = std::shared_ptr<HeadPreview>;

        void setId(lua_State* lua, const char* key, const ESM::RefId& id)
        {
            pushString(lua, Misc::StringUtils::lowerCase(id.serializeText()));
            lua_setfield(lua, -2, key);
        }

        const char* magnitudeUnit(ESM::MagicEffect::MagnitudeDisplayType type)
        {
            switch (type)
            {
                case ESM::MagicEffect::MDT_Feet:
                    return "Feet";
                case ESM::MagicEffect::MDT_Level:
                    return "Level";
                case ESM::MagicEffect::MDT_Percentage:
                    return "Percentage";
                case ESM::MagicEffect::MDT_Points:
                    return "Points";
                case ESM::MagicEffect::MDT_TimesInt:
                    return "TimesInt";
                default:
                    return "None";
            }
        }

        void pushEffects(lua_State* lua, const ESM::Spell& spell, const MWWorld::ESMStore& store, const VFS::Manager& vfs)
        {
            lua_newtable(lua);
            int index = 0;
            for (const auto& entry : spell.mEffects.mList)
            {
                const auto& data = entry.mData;
                const auto* effect = store.get<ESM::MagicEffect>().search(data.mEffectID);
                if (!effect)
                    continue;

                const auto* attribute = store.get<ESM::Attribute>().search(data.mAttribute);
                const auto* skill = store.get<ESM::Skill>().search(data.mSkill);
                lua_newtable(lua);
                setId(lua, "Id", effect->mId);
                pushString(lua, MWMechanics::getMagicEffectString(*effect, attribute, skill));
                lua_setfield(lua, -2, "Name");
                pushString(lua, Misc::ResourceHelpers::correctIconPath(effect->mIcon.getNormalized(), vfs));
                lua_setfield(lua, -2, "Icon");
                lua_pushstring(lua, magnitudeUnit(effect->getMagnitudeDisplayType()));
                lua_setfield(lua, -2, "MagnitudeUnit");
                lua_pushinteger(lua, data.mMagnMin);
                lua_setfield(lua, -2, "MinMagnitude");
                lua_pushinteger(lua, data.mMagnMax);
                lua_setfield(lua, -2, "MaxMagnitude");
                lua_pushinteger(lua, data.mArea);
                lua_setfield(lua, -2, "Area");
                lua_pushinteger(lua, data.mDuration);
                lua_setfield(lua, -2, "Duration");
                lua_pushboolean(lua, effect->mData.mFlags & ESM::MagicEffect::NoDuration);
                lua_setfield(lua, -2, "NoDuration");
                lua_pushboolean(lua, effect->mData.mFlags & ESM::MagicEffect::AppliedOnce);
                lua_setfield(lua, -2, "AppliedOnce");
                const char* range = "Self";
                if (data.mRange == ESM::RT_Touch)
                    range = "Touch";
                else if (data.mRange == ESM::RT_Target)
                    range = "Target";
                lua_pushstring(lua, range);
                lua_setfield(lua, -2, "Range");
                lua_rawseti(lua, -2, ++index);
            }
        }

        void pushSpells(lua_State* lua, const std::vector<ESM::RefId>& spells, const MWWorld::ESMStore& store,
            const VFS::Manager& vfs)
        {
            lua_newtable(lua);
            int index = 0;
            for (const auto& id : spells)
            {
                const auto* spell = store.get<ESM::Spell>().search(id);
                if (!spell)
                    continue;

                const auto type = spell->mData.mType;
                const char* category;
                if (type == ESM::Spell::ST_Spell)
                    category = "Spell";
                else if (type == ESM::Spell::ST_Ability)
                    category = "Ability";
                else if (type == ESM::Spell::ST_Power)
                    category = "Power";
                else
                    continue;

                lua_newtable(lua);
                setId(lua, "Id", id);
                pushString(lua, spell->mName);
                lua_setfield(lua, -2, "Name");
                lua_pushstring(lua, category);
                lua_setfield(lua, -2, "Type");
                pushEffects(lua, *spell, store, vfs);
                lua_setfield(lua, -2, "Effects");
                lua_rawseti(lua, -2, ++index);
            }
        }

        int getCustomClass(lua_State* lua)
        {
            auto& scope = *static_cast<Runtime*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const auto* page = scope.localInteraction();
            if (!page || page->mTarget != "mwscript:Class" || !page->mData.contains("Custom"))
            {
                lua_pushnil(lua);
                return 1;
            }
            const auto& data = page->mData;
            const auto& name = std::get<std::string>(data.at("Class"));
            const auto specialization = static_cast<int>(std::get<double>(data.at("Specialization")));
            lua_newtable(lua);
            pushString(lua, name);
            lua_setfield(lua, -2, "Name");
            pushString(lua, std::get<std::string>(data.at("Description")));
            lua_setfield(lua, -2, "Description");
            pushString(lua, ESM::Class::specializationIndexToLuaId.at(specialization));
            lua_setfield(lua, -2, "Specialization");
            const auto pushSlots = [&](std::string_view prefix, int count, const char* key) {
                lua_newtable(lua);
                for (int i = 0; i < count; ++i)
                {
                    pushString(lua, std::get<std::string>(data.at(std::string(prefix) + std::to_string(i))));
                    lua_rawseti(lua, -2, i + 1);
                }
                lua_setfield(lua, -2, key);
            };
            pushSlots("Attribute", 2, "FavoriteAttributes");
            pushSlots("Major", 5, "MajorSkills");
            pushSlots("Minor", 5, "MinorSkills");
            return 1;
        }

        int getCharacterReview(lua_State* lua)
        {
            auto& scope = *static_cast<Runtime*>(lua_touserdata(lua, lua_upvalueindex(1)));
            const auto* page = scope.localInteraction();
            if (!page || page->mTarget != "mwscript:Review")
            {
                lua_pushnil(lua);
                return 1;
            }

            const auto& environment = MWBase::Environment::get();
            const auto& store = *environment.getESMStore();
            const auto spells = pushCharacterReview(lua, store, page->mData);
            pushSpells(lua, spells, store, *environment.getResourceSystem()->getVFS());
            lua_setfield(lua, -2, "Spells");
            return 1;
        }

        int getBirthSigns(lua_State* lua)
        {
            const auto& environment = MWBase::Environment::get();
            const auto& store = *environment.getESMStore();
            const auto& vfs = *environment.getResourceSystem()->getVFS();
            lua_newtable(lua);
            int index = 0;
            for (const auto& sign : store.get<ESM::BirthSign>())
            {
                lua_newtable(lua);
                setId(lua, "Id", sign.mId);
                pushString(lua, sign.mName);
                lua_setfield(lua, -2, "Name");
                pushString(lua, Misc::ResourceHelpers::correctTexturePath(sign.mTexture.getNormalized(), vfs));
                lua_setfield(lua, -2, "Texture");
                pushString(lua, sign.mDescription);
                lua_setfield(lua, -2, "Description");
                pushSpells(lua, sign.mPowers.mList, store, vfs);
                lua_setfield(lua, -2, "Spells");
                lua_rawseti(lua, -2, ++index);
            }
            return 1;
        }

        void pushStat(lua_State* lua, const auto& record)
        {
            lua_newtable(lua);
            pushString(lua, record.mId.getRefIdString());
            lua_setfield(lua, -2, "Id");
            pushString(lua, record.mName);
            lua_setfield(lua, -2, "Name");
            pushString(lua, record.mDescription);
            lua_setfield(lua, -2, "Description");
            pushString(lua, record.mIcon.getNormalized().value());
            lua_setfield(lua, -2, "Icon");
        }

        int getAttributes(lua_State* lua)
        {
            const auto& store = *MWBase::Environment::get().getESMStore();
            lua_newtable(lua);
            const auto& attributes = store.get<ESM::Attribute>();
            for (int index = 0; index < ESM::Attribute::Length; ++index)
            {
                pushStat(lua, *attributes.find(ESM::Attribute::indexToRefId(index)));
                lua_rawseti(lua, -2, index + 1);
            }
            return 1;
        }

        int getSkills(lua_State* lua)
        {
            const auto& store = *MWBase::Environment::get().getESMStore();
            lua_newtable(lua);
            int index = 0;
            for (const auto& skill : store.get<ESM::Skill>())
            {
                pushStat(lua, skill);
                pushString(lua, skill.mData.mAttribute.getRefIdString());
                lua_setfield(lua, -2, "GoverningAttribute");
                pushString(lua, ESM::Class::specializationIndexToLuaId.at(skill.mData.mSpecialization));
                lua_setfield(lua, -2, "Specialization");
                lua_rawseti(lua, -2, ++index);
            }
            return 1;
        }

        void pushParts(lua_State* lua, const ESM::RefId& race, bool female)
        {
            lua_newtable(lua);
            lua_newtable(lua);
            lua_newtable(lua);
            int heads = 0, hairs = 0;
            for (const auto& part : MWBase::Environment::get().getESMStore()->get<ESM::BodyPart>())
            {
                if (part.mRace != race || bool(part.mData.mFlags & ESM::BodyPart::BPF_Female) != female
                    || !ESM::isPlayableAppearancePart(part))
                    continue;
                pushString(lua, Misc::StringUtils::lowerCase(part.mId.serializeText()));
                if (part.mData.mPart == ESM::BodyPart::MP_Head)
                    lua_rawseti(lua, -3, ++heads);
                else
                    lua_rawseti(lua, -2, ++hairs);
            }
            lua_setfield(lua, -3, "Hairs");
            lua_setfield(lua, -2, "Heads");
            lua_setfield(lua, -2, female ? "Female" : "Male");
        }

        int getRaces(lua_State* lua)
        {
            const auto& store = *MWBase::Environment::get().getESMStore();
            lua_newtable(lua);
            int index = 0;
            for (const auto& race : store.get<ESM::Race>())
            {
                if (!(race.mData.mFlags & ESM::Race::Playable))
                    continue;
                lua_newtable(lua);
                setId(lua, "Id", race.mId);
                pushString(lua, race.mName);
                lua_setfield(lua, -2, "Name");
                pushParts(lua, race.mId, false);
                pushParts(lua, race.mId, true);

                lua_newtable(lua);
                int skills = 0;
                for (const auto& bonus : race.mData.mBonus)
                {
                    const auto* skill = store.get<ESM::Skill>().search(bonus.mSkill);
                    if (!skill)
                        continue;
                    lua_newtable(lua);
                    pushString(lua, skill->mName);
                    lua_setfield(lua, -2, "Name");
                    pushString(lua, skill->mDescription);
                    lua_setfield(lua, -2, "Description");
                    lua_pushinteger(lua, bonus.mBonus);
                    lua_setfield(lua, -2, "Bonus");
                    lua_rawseti(lua, -2, ++skills);
                }
                lua_setfield(lua, -2, "SkillBonuses");

                lua_newtable(lua);
                int powers = 0;
                for (const auto& id : race.mPowers.mList)
                {
                    if (const auto* spell = store.get<ESM::Spell>().search(id))
                    {
                        pushString(lua, spell->mName);
                        lua_rawseti(lua, -2, ++powers);
                    }
                }
                lua_setfield(lua, -2, "Specials");
                lua_rawseti(lua, -2, ++index);
            }
            return 1;
        }

        int getAppearance(lua_State* lua)
        {
            const auto& npc = *MWBase::Environment::get().getWorld()->getPlayerPtr().get<ESM::NPC>()->mBase;
            lua_newtable(lua);
            setId(lua, "Race", npc.mRace);
            setId(lua, "Head", npc.mHead);
            setId(lua, "Hair", npc.mHair);
            lua_pushboolean(lua, !npc.isMale());
            lua_setfield(lua, -2, "Female");
            return 1;
        }

        int createHeadPreview(lua_State* lua)
        {
            auto& screen = handle<std::shared_ptr<UiRuntime::Screen>>(lua, lua_upvalueindex(1), screenType);
            auto& images = screen->mViewports;
            std::erase_if(images, [](const auto& image) { return image.expired() || image.lock()->mSize.width == 0; });
            if (images.size() >= 16)
                throw std::runtime_error("Too many active viewports");
            auto preview = std::make_shared<HeadPreview>();
            preview->mScene = MWBase::Environment::get().getWorld()->getRenderingManager()->createRaceSelectionPreview();
            preview->mSize = { preview->mScene->getTextureWidth(), preview->mScene->getTextureHeight() };
            preview->mTexture = preview->mScene->makeGuiTexture();
            images.push_back(preview);
            pushUserdata(lua, previewType, preview);
            pushUserdata(lua, imageResourceType, ImageResource{ nullptr, {}, true, preview });
            return 2;
        }

        HeadPreview& getPreview(lua_State* lua)
        {
            auto& preview = *handle<Handle>(lua, 1, previewType);
            if (!preview.mScene)
                throw std::runtime_error("Head preview has been destroyed");
            return preview;
        }

        int setAppearance(lua_State* lua)
        {
            auto& preview = getPreview(lua);
            auto npc = preview.mScene->getPrototype();
            npc.mRace = ESM::RefId::stringRefId(checkString(lua, 2));
            npc.setIsMale(!checkBoolean(lua, 3));
            npc.mHead = ESM::RefId::stringRefId(checkString(lua, 4));
            npc.mHair = ESM::RefId::stringRefId(checkString(lua, 5));
            if (!isValidAppearance(npc))
                throw std::invalid_argument("Invalid racial appearance");
            preview.mScene->setPrototype(npc);
            preview.mScene->setAngle(preview.mAngle);
            return 0;
        }

        int setAngle(lua_State* lua)
        {
            auto& preview = getPreview(lua);
            const auto angle = static_cast<float>(checkNumber(lua, 2));
            if (!std::isfinite(angle))
                throw std::invalid_argument("Expected a finite angle in radians");
            preview.mAngle = angle;
            preview.mScene->setAngle(angle);
            return 0;
        }

        int destroy(lua_State* lua)
        {
            handle<Handle>(lua, 1, previewType)->destroy();
            return 0;
        }
    }
}
