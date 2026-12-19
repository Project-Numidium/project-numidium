#include "types.hpp"

#include "nativerecord.hpp"

#include <components/esm3/loadbody.hpp>
#include <components/lua/luastate.hpp>

namespace MWLua
{
    void addBodyPartBindings(lua_State* lua, const Context&)
    {
        addRecordFunctionBinding<ESM::BodyPart>(lua);

        Types::RecordFields<ESM::BodyPart, false> record(lua, "ESM3_BodyPart");
        record.idProperty(false);
        record.field<&ESM::BodyPart::mRace>("race");
        record.model();
        record.property<[](const ESM::BodyPart& value) -> bool {
            return value.mData.mFlags & ESM::BodyPart::BPF_Female;
        }>("isFemale");
        record.property<[](const ESM::BodyPart& value) {
            return !(value.mData.mFlags & ESM::BodyPart::BPF_NotPlayable);
        }>("isPlayable");
        record.property<[](const ESM::BodyPart& value) -> bool { return value.mData.mVampire; }>("isVampire");
        record.property<[](const ESM::BodyPart& value) -> std::optional<std::string_view> {
            switch (value.mData.mType)
            {
                case ESM::BodyPart::MT_Skin:
                    return "skin";
                case ESM::BodyPart::MT_Clothing:
                    return "clothing";
                case ESM::BodyPart::MT_Armor:
                    return "armor";
                default:
                    return {};
            }
        }>("type");
        record.finish();
    }
}
