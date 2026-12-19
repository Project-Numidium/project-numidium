#include "types.hpp"

#include "nativerecord.hpp"

#include <components/esm3/loadligh.hpp>
#include <components/lua/luastate.hpp>
#include <components/lua/util.hpp>
#include <components/misc/color.hpp>
#include <components/misc/finitevalues.hpp>
#include <components/misc/resourcehelpers.hpp>

namespace MWLua
{
    namespace
    {
        template <bool Writable>
        void addUserType(lua_State* lua)
        {
            Types::RecordFields<ESM::Light, Writable> record(lua, "ESM3_Light");
            record.idProperty(false);

            record.template field<&ESM::Light::mName>("name");
            record.model();
            record.icon();
            record.template field<&ESM::Light::mSound>("sound");
            record.template field<&ESM::Light::mScript>("mwscript");
            record.template field<&ESM::Light::mData, &ESM::Light::LHDTstruct::mWeight>("weight");
            record.template field<&ESM::Light::mData, &ESM::Light::LHDTstruct::mValue>("value");
            record.template field<&ESM::Light::mData, &ESM::Light::LHDTstruct::mTime>("duration");
            record.template field<&ESM::Light::mData, &ESM::Light::LHDTstruct::mRadius>("radius");
            record.template property<[](const ESM::Light& value) { return Misc::Color::fromRGB(value.mData.mColor); },
                [](ESM::Light& value, lua_State* state, int index) {
                    value.mData.mColor = Types::readField<Misc::Color>(state, index).toRGBA();
                }>("color");
            record.template flag<ESM::Light::Carry, &ESM::Light::mData, &ESM::Light::LHDTstruct::mFlags>("isCarriable");
            record.template flag<ESM::Light::Dynamic, &ESM::Light::mData, &ESM::Light::LHDTstruct::mFlags>("isDynamic");
            record.template flag<ESM::Light::Fire, &ESM::Light::mData, &ESM::Light::LHDTstruct::mFlags>("isFire");
            record.template flag<ESM::Light::Flicker, &ESM::Light::mData, &ESM::Light::LHDTstruct::mFlags>("isFlicker");
            record.template flag<ESM::Light::FlickerSlow, &ESM::Light::mData, &ESM::Light::LHDTstruct::mFlags>(
                "isFlickerSlow");
            record.template flag<ESM::Light::Negative, &ESM::Light::mData, &ESM::Light::LHDTstruct::mFlags>(
                "isNegative");
            record.template flag<ESM::Light::OffDefault, &ESM::Light::mData, &ESM::Light::LHDTstruct::mFlags>(
                "isOffByDefault");
            record.template flag<ESM::Light::Pulse, &ESM::Light::mData, &ESM::Light::LHDTstruct::mFlags>("isPulse");
            record.template flag<ESM::Light::PulseSlow, &ESM::Light::mData, &ESM::Light::LHDTstruct::mFlags>(
                "isPulseSlow");
            record.finish();
        }
    }

    // Populates a light struct from a Lua table.
    ESM::Light tableToLight(lua_State* lua, int index)
    {
        const Types::DraftTable rec(lua, index);
        auto light = rec.fromTemplate<ESM::Light>();
        rec.assign("name", light.mName);
        rec.model(light.mModel);
        rec.assign("icon", light.mIcon);
        rec.assign("mwscript", light.mScript);
        rec.assign("weight", light.mData.mWeight);
        rec.assign("value", light.mData.mValue);
        rec.assign("duration", light.mData.mTime);
        rec.assign("radius", light.mData.mRadius);
        rec.withField("color", [&](lua_State* state, int value) {
            if (const auto color = LuaUtil::readMathValue<Misc::Color>(state, value))
                light.mData.mColor = color->toRGBA();
            else
                light.mData.mColor = Types::readField<uint32_t>(state, value);
        });
        rec.flag("isCarriable", light.mData.mFlags, ESM::Light::Carry);
        rec.flag("isDynamic", light.mData.mFlags, ESM::Light::Dynamic);
        rec.flag("isFire", light.mData.mFlags, ESM::Light::Fire);
        rec.flag("isFlicker", light.mData.mFlags, ESM::Light::Flicker);
        rec.flag("isFlickerSlow", light.mData.mFlags, ESM::Light::FlickerSlow);
        rec.flag("isNegative", light.mData.mFlags, ESM::Light::Negative);
        rec.flag("isOffByDefault", light.mData.mFlags, ESM::Light::OffDefault);
        rec.flag("isPulse", light.mData.mFlags, ESM::Light::Pulse);
        rec.flag("isPulseSlow", light.mData.mFlags, ESM::Light::PulseSlow);

        return light;
    }

    void addMutableLightType(lua_State* lua)
    {
        addUserType<true>(lua);
    }

    void addLightBindings(lua_State* lua, const Context&)
    {
        addRecordFunctionBinding<ESM::Light>(lua);
        Types::addDraftFunction<tableToLight>(lua);
        addUserType<false>(lua);
    }
}
