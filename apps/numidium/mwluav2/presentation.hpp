#ifndef NUMIDIUM_MWLUAV2_PRESENTATION_HPP
#define NUMIDIUM_MWLUAV2_PRESENTATION_HPP

#include <components/lua/binding.hpp>
#include <components/luav2/sessionrules.hpp>
#include <components/render/scene.hpp>

#include <cmath>
#include <stdexcept>

namespace LuaV2
{
    struct Presentation
    {
        Render::Perspective mProjection{};
        std::string mNormalMapPattern;
        LuaUtil::Binding::RegistryRef mCamera;
    };

    inline Presentation loadPresentation(lua_State* lua, const std::shared_ptr<const RecordCatalog>& records)
    {
        using namespace LuaUtil::Binding;
        StackGuard guard(lua);
        const auto* rules = sessionRules(records);
        if (!rules)
            throw std::runtime_error("Missing session presentation rules");
        rules->pushFunction(lua, "Presentation");
        call(lua, 0, 2);
        if (!lua_isfunction(lua, -1))
            throw std::invalid_argument("Expected camera policy");
        Presentation result;
        result.mCamera = RegistryRef(lua, -1);
        lua_pop(lua, 1);
        if (!lua_istable(lua, -1))
            throw std::invalid_argument("Expected presentation settings");
        const auto read = [&](const char* name) {
            lua_rawgetfield(lua, -1, name);
            const auto value = static_cast<float>(checkNumber(lua, -1));
            lua_pop(lua, 1);
            if (!std::isfinite(value) || value <= 0)
                throw std::invalid_argument("Invalid projection setting: " + std::string(name));
            return value;
        };
        auto& projection = result.mProjection;
        projection.mVerticalFovDegrees = read("VerticalFieldOfView");
        projection.mNear = read("NearClip");
        projection.mFar = read("FarClip");
        if (projection.mVerticalFovDegrees >= 180 || projection.mFar <= projection.mNear)
            throw std::invalid_argument("Invalid camera frustum");
        lua_rawgetfield(lua, -1, "NormalMapPattern");
        result.mNormalMapPattern = checkString(lua, -1);
        return result;
    }
}

#endif
