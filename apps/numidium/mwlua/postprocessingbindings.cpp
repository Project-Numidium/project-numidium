#include "postprocessingbindings.hpp"

#include "MyGUI_LanguageManager.h"

#include <type_traits>

#include "nativefunction.hpp"
#include <components/misc/convert.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwrender/postprocessor.hpp"

#include "context.hpp"
#include "luamanagerimp.hpp"

#include <format>

namespace
{
    std::string getLocalizedMyGUIString(std::string_view unlocalized)
    {
        return MyGUI::LanguageManager::getInstance().replaceTags(MyGUI::UString(unlocalized)).asUTF8();
    }
}

namespace MWLua
{
    struct Shader
    {
        std::shared_ptr<Fx::Technique> mShader;

        Shader(std::shared_ptr<Fx::Technique> shader)
            : mShader(std::move(shader))
        {
        }

        std::string toString() const
        {
            if (!mShader)
                return "Shader(nil)";

            return std::format("Shader({}, {})", mShader->getName(), mShader->getFileName().value());
        }

        enum
        {
            Action_None,
            Action_Enable,
            Action_Disable
        } mQueuedAction = Action_None;
    };

    // Lua vectors are glm; shader uniforms are still osg.
    template <class T>
    struct UniformType
    {
        using Type = T;
    };
    template <>
    struct UniformType<glm::vec2>
    {
        using Type = osg::Vec2f;
    };
    template <>
    struct UniformType<glm::vec3>
    {
        using Type = osg::Vec3f;
    };
    template <>
    struct UniformType<glm::vec4>
    {
        using Type = osg::Vec4f;
    };

    template <class T>
    typename UniformType<T>::Type toUniform(const T& value)
    {
        if constexpr (std::is_same_v<T, typename UniformType<T>::Type>)
            return value;
        else
            return Misc::Convert::toOsg(value);
    }

    namespace
    {
        using namespace LuaUtil::Binding;
        constexpr char shaderType[] = "Numidium.Postprocessing.Shader";

        MWRender::PostProcessor& postProcessor()
        {
            return *MWBase::Environment::get().getWorld()->getPostProcessor();
        }

        const std::shared_ptr<Shader>& readShader(lua_State* lua, int index)
        {
            return *static_cast<const std::shared_ptr<Shader>*>(luaL_checkudata(lua, index, shaderType));
        }

        void pushShader(lua_State* lua, const std::shared_ptr<Fx::Technique>& technique)
        {
            pushUserdata(lua, shaderType, std::make_shared<Shader>(technique));
        }

        template <class T>
        auto getSetter(LuaManager* manager)
        {
            return [manager](Native::Value self, const std::string& name, const T& value) {
                const auto shader = readShader(self.lua, self.index)->mShader;
                manager->addAction(
                    [shader, name, value = toUniform(value)] { postProcessor().setUniform(shader, name, value); },
                    "SetUniformShaderAction");
            };
        }

        template <class T>
        auto getArraySetter(LuaManager* manager)
        {
            return [manager](Native::Value self, const std::string& name, const Native::Table& table) {
                const auto shader = readShader(self.lua, self.index)->mShader;
                const auto targetSize = postProcessor().getUniformSize(shader, name);
                if (!targetSize)
                    throw std::runtime_error(std::format("Failed setting uniform array '{}'", name));

                const auto size = static_cast<size_t>(lua_objlen(table.lua, table.index));
                if (*targetSize != size)
                    throw std::runtime_error(
                        std::format("Mismatching uniform array size, got {} expected {}", size, *targetSize));

                std::vector<typename UniformType<T>::Type> values;
                values.reserve(size);
                StackGuard stack(table.lua);
                for (size_t i = 0; i < size; ++i)
                {
                    lua_pushinteger(table.lua, static_cast<int>(i + 1));
                    lua_gettable(table.lua, table.index);
                    values.push_back(toUniform(Native::read<T>(table.lua, -1)));
                    lua_pop(table.lua, 1);
                }
                manager->addAction(
                    [shader, name, values = std::move(values)] { postProcessor().setUniform(shader, name, values); },
                    "SetUniformShaderAction");
            };
        }

        void registerShader(lua_State* lua, LuaManager* manager)
        {
            if (luaL_newmetatable(lua, shaderType))
            {
                setFunction<+[](lua_State* state) -> int {
                    pushString(state, readShader(state, 1)->toString());
                    return 1;
                }>(lua, "__tostring");

                lua_newtable(lua);
                Native::bind(lua, "enable", [manager](Native::Value self, std::optional<int> pos) {
                    auto shader = readShader(self.lua, self.index);
                    if (shader->mShader && shader->mShader->isValid())
                        shader->mQueuedAction = Shader::Action_Enable;
                    manager->addAction([shader = std::move(shader), pos] {
                        shader->mQueuedAction = Shader::Action_None;
                        if (postProcessor().enableTechnique(shader->mShader, pos)
                            == MWRender::PostProcessor::Status_Error)
                            throw std::runtime_error(
                                std::format("Failed enabling shader '{}'", shader->mShader->getName()));
                    });
                });
                Native::bind(lua, "disable", [manager](Native::Value self) {
                    auto shader = readShader(self.lua, self.index);
                    shader->mQueuedAction = Shader::Action_Disable;
                    manager->addAction([shader = std::move(shader)] {
                        shader->mQueuedAction = Shader::Action_None;
                        if (postProcessor().disableTechnique(shader->mShader) == MWRender::PostProcessor::Status_Error)
                            throw std::runtime_error(
                                std::format("Failed disabling shader '{}'", shader->mShader->getName()));
                    });
                });
                Native::bind(lua, "isEnabled", [](Native::Value self) {
                    const auto& shader = *readShader(self.lua, self.index);
                    if (shader.mQueuedAction == Shader::Action_Enable)
                        return true;
                    if (shader.mQueuedAction == Shader::Action_Disable)
                        return false;
                    return postProcessor().isTechniqueEnabled(shader.mShader);
                });
                Native::bind(lua, "setBool", getSetter<bool>(manager));
                Native::bind(lua, "setFloat", getSetter<float>(manager));
                Native::bind(lua, "setInt", getSetter<int>(manager));
                Native::bind(lua, "setVector2", getSetter<glm::vec2>(manager));
                Native::bind(lua, "setVector3", getSetter<glm::vec3>(manager));
                Native::bind(lua, "setVector4", getSetter<glm::vec4>(manager));
                Native::bind(lua, "setFloatArray", getArraySetter<float>(manager));
                Native::bind(lua, "setIntArray", getArraySetter<int>(manager));
                Native::bind(lua, "setVector2Array", getArraySetter<glm::vec2>(manager));
                Native::bind(lua, "setVector3Array", getArraySetter<glm::vec3>(manager));
                Native::bind(lua, "setVector4Array", getArraySetter<glm::vec4>(manager));

                setFunction<+[](lua_State* state) -> int {
                    if (lua_type(state, 2) == LUA_TSTRING)
                    {
                        const auto key = checkString(state, 2);
                        const auto& shader = readShader(state, 1)->mShader;
                        if (key == "name")
                            pushString(state, getLocalizedMyGUIString(shader->getName()));
                        else if (key == "author")
                            pushString(state, getLocalizedMyGUIString(shader->getAuthor()));
                        else if (key == "description")
                            pushString(state, getLocalizedMyGUIString(shader->getDescription()));
                        else if (key == "version")
                            pushString(state, getLocalizedMyGUIString(shader->getVersion()));
                        else
                        {
                            lua_pushvalue(state, 2);
                            lua_rawget(state, lua_upvalueindex(1));
                        }
                    }
                    else
                        lua_pushnil(state);
                    return 1;
                }>(lua, "__index", 1);
            }
            lua_pop(lua, 1);
        }
    }

    void pushPostprocessingPackage(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        registerShader(lua, context.mLuaManager);
        lua_newtable(lua);
        setFunction<+[](lua_State* state) -> int {
            const std::string name(checkString(state, 1));
            const auto technique = postProcessor().loadTechnique(name, false);
            if (!technique || !technique->isValid())
                throw std::runtime_error(std::format("Failed loading shader '{}'", name));
            pushShader(state, technique);
            return 1;
        }>(lua, "load");
        setFunction<+[](lua_State* state) -> int {
            lua_newtable(state);
            int index = 1;
            for (const auto& shader : postProcessor().getChain())
            {
                if (!shader->getInternal())
                {
                    pushShader(state, shader);
                    lua_rawseti(state, -2, index++);
                }
            }
            return 1;
        }>(lua, "getChain");
        LuaUtil::wrapReadOnly(lua);
    }
}
