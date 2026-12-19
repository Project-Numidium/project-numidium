#include "enums.hpp"

#include <components/luav2/replicationservice.hpp>

#include "../../mwbase/inputmanager.hpp"

#include <cstddef>
#include <utility>

#include <components/lua/binding.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        constexpr char enumType[] = "LuaV2.EnumItem";
        constexpr char enumRegistry[] = "LuaV2.Enums";
        template <class T, std::size_t N>
        struct EnumDefinition
        {
            const char* mName;
            std::pair<T, const char*> mItems[N];
        };

        using Mode = MWRender::Camera::Mode;
        constexpr EnumDefinition<Mode, 5> cameraModes{ "CameraMode",
            {
                { Mode::Static, "Static" },
                { Mode::FirstPerson, "FirstPerson" },
                { Mode::ThirdPerson, "ThirdPerson" },
                { Mode::Vanity, "Vanity" },
                { Mode::Preview, "Preview" },
            } };

        constexpr EnumDefinition<MWBase::CursorMode, 3> cursorModes{ "CursorMode",
            {
                { MWBase::CursorMode::Free, "Free" },
                { MWBase::CursorMode::Confined, "Confined" },
                { MWBase::CursorMode::Locked, "Locked" },
            } };

        constexpr EnumDefinition<Alignment, 4> alignments{ "Alignment",
            {
                { Alignment::Start, "Start" },
                { Alignment::Center, "Center" },
                { Alignment::End, "End" },
                { Alignment::Stretch, "Stretch" },
            } };

        constexpr EnumDefinition<Justification, 6> justifications{ "Justification",
            {
                { Justification::Start, "Start" },
                { Justification::Center, "Center" },
                { Justification::End, "End" },
                { Justification::SpaceBetween, "SpaceBetween" },
                { Justification::SpaceAround, "SpaceAround" },
                { Justification::SpaceEvenly, "SpaceEvenly" },
            } };

        constexpr EnumDefinition<FlexDirection, 2> directions{ "FlexDirection",
            {
                { FlexDirection::Row, "Row" },
                { FlexDirection::Column, "Column" },
            } };

        constexpr EnumDefinition<LoadingStage, 13> loadingStages{ "LoadingStage",
            {
                { LoadingStage::Idle, "Idle" },
                { LoadingStage::Content, "Content" },
                { LoadingStage::Records, "Records" },
                { LoadingStage::Cells, "Cells" },
                { LoadingStage::Collision, "Collision" },
                { LoadingStage::Terrain, "Terrain" },
                { LoadingStage::World, "World" },
                { LoadingStage::Player, "Player" },
                { LoadingStage::Scene, "Scene" },
                { LoadingStage::Ready, "Ready" },
                { LoadingStage::Save, "Save" },
                { LoadingStage::Load, "Load" },
                { LoadingStage::Other, "Other" },
            } };

        constexpr EnumDefinition<DominantAxis, 2> axes{ "DominantAxis",
            {
                { DominantAxis::X, "X" },
                { DominantAxis::Y, "Y" },
            } };

        constexpr EnumDefinition<TrackKind, 3> trackKinds{ "GridTrackKind",
            {
                { TrackKind::Auto, "Auto" },
                { TrackKind::Pixels, "Pixels" },
                { TrackKind::Fraction, "Fraction" },
            } };

        constexpr EnumDefinition<PreferredInput, 3> preferredInputs{ "PreferredInput",
            {
                { PreferredInput::KeyboardAndMouse, "KeyboardAndMouse" },
                { PreferredInput::Gamepad, "Gamepad" },
                { PreferredInput::Touch, "Touch" },
            } };

        constexpr EnumDefinition<InputDevice, 5> inputDevices{ "InputDevice",
            {
                { InputDevice::Keyboard, "Keyboard" },
                { InputDevice::Controller, "Controller" },
                { InputDevice::Pointer, "Pointer" },
                { InputDevice::Touch, "Touch" },
                { InputDevice::Sensor, "Sensor" },
            } };

        constexpr EnumDefinition<Settings::WindowMode, 3> windowModes{ "WindowMode",
            {
                { Settings::WindowMode::Fullscreen, "Fullscreen" },
                { Settings::WindowMode::WindowedFullscreen, "BorderlessFullscreen" },
                { Settings::WindowMode::Windowed, "Windowed" },
            } };

        constexpr EnumDefinition<SDLUtil::VSyncMode, 3> vSyncModes{ "VSyncMode",
            {
                { SDLUtil::VSyncMode::Disabled, "Disabled" },
                { SDLUtil::VSyncMode::Enabled, "Enabled" },
                { SDLUtil::VSyncMode::Adaptive, "Adaptive" },
            } };

        int indexEnumItem(lua_State* lua);
        template <class T, std::size_t N>
        void addEnum(lua_State* lua, const EnumDefinition<T, N>& definition);
    }

    void registerEnums(lua_State* lua)
    {
        luaL_newmetatable(lua, enumType);
        setFunction<indexEnumItem>(lua, "__index");
        lua_pushboolean(lua, false);
        lua_setfield(lua, -2, "__metatable");
        lua_pop(lua, 1);

        lua_newtable(lua);
        addEnum(lua, alignments);
        addEnum(lua, justifications);
        addEnum(lua, directions);
        addEnum(lua, axes);
        addEnum(lua, loadingStages);
        addEnum(lua, trackKinds);
        addEnum(lua, inputDevices);
        addEnum(lua, preferredInputs);
        addEnum(lua, cameraModes);
        addEnum(lua, cursorModes);
        addEnum(lua, windowModes);
        addEnum(lua, vSyncModes);
        LuaV2::pushReplicationScopes(lua);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, LUA_REGISTRYINDEX, enumRegistry);
    }

    namespace
    {
        struct EnumItem
        {
            std::string_view mFamily;
            std::string_view mName;
            int mValue;
        };

        template <class T, std::size_t N>
        void addEnum(lua_State* lua, const EnumDefinition<T, N>& definition)
        {
            lua_newtable(lua);
            for (const auto& [value, name] : definition.mItems)
            {
                pushUserdata(lua, enumType, EnumItem{ definition.mName, name, static_cast<int>(value) });
                lua_setfield(lua, -2, name);
            }
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, definition.mName);
        }

        int indexEnumItem(lua_State* state)
        {
            const auto* value = static_cast<const EnumItem*>(testUserdata(state, 1, enumType));
            if (!value)
                throw std::runtime_error("Expected an enum item");
            const auto key = checkString(state, 2);
            if (key == "Name")
                pushString(state, value->mName);
            else if (key == "Value")
                lua_pushinteger(state, value->mValue);
            else
                throw std::runtime_error(std::format("Unknown enum item property '{}'", key));
            return 1;
        }

        template <class T, std::size_t N>
        void pushEnum(lua_State* lua, const EnumDefinition<T, N>& definition, T value)
        {
            for (const auto& [item, name] : definition.mItems)
            {
                if (item != value)
                    continue;
                pushEnums(lua);
                lua_getfield(lua, -1, definition.mName);
                lua_getfield(lua, -1, name);
                lua_remove(lua, -2);
                lua_remove(lua, -2);
                return;
            }
            throw std::runtime_error(std::format("Unknown Numidium.Enum.{} value", definition.mName));
        }

        template <class T, std::size_t N>
        T readEnum(lua_State* lua, const EnumDefinition<T, N>& definition, int index)
        {
            const auto* value = static_cast<const EnumItem*>(testUserdata(lua, index, enumType));
            if (!value || value->mFamily != definition.mName)
                throw std::runtime_error(std::format("Expected Numidium.Enum.{} value", definition.mName));
            return static_cast<T>(value->mValue);
        }
    }

    void pushEnums(lua_State* lua)
    {
        lua_getfield(lua, LUA_REGISTRYINDEX, enumRegistry);
    }

    void pushAlignment(lua_State* lua, Alignment value)
    {
        pushEnum(lua, alignments, value);
    }

    Alignment readAlignment(lua_State* lua, int index)
    {
        return readEnum(lua, alignments, index);
    }

    void pushJustification(lua_State* lua, Justification value)
    {
        pushEnum(lua, justifications, value);
    }

    Justification readJustification(lua_State* lua, int index)
    {
        return readEnum(lua, justifications, index);
    }

    void pushFlexDirection(lua_State* lua, FlexDirection value)
    {
        pushEnum(lua, directions, value);
    }

    FlexDirection readFlexDirection(lua_State* lua, int index)
    {
        return readEnum(lua, directions, index);
    }

    void pushLoadingStage(lua_State* lua, LoadingStage value)
    {
        pushEnum(lua, loadingStages, value);
    }

    void pushDominantAxis(lua_State* lua, DominantAxis value)
    {
        pushEnum(lua, axes, value);
    }

    DominantAxis readDominantAxis(lua_State* lua, int index)
    {
        return readEnum(lua, axes, index);
    }

    void pushGridTrackKind(lua_State* lua, TrackKind value)
    {
        pushEnum(lua, trackKinds, value);
    }

    void pushPreferredInput(lua_State* lua, PreferredInput value)
    {
        pushEnum(lua, preferredInputs, value);
    }

    void pushInputDevice(lua_State* lua, InputDevice value)
    {
        pushEnum(lua, inputDevices, value);
    }

    void pushCameraMode(lua_State* lua, MWRender::Camera::Mode value)
    {
        pushEnum(lua, cameraModes, value);
    }

    MWRender::Camera::Mode readCameraMode(lua_State* lua, int index)
    {
        return readEnum(lua, cameraModes, index);
    }

    MWBase::CursorMode readCursorMode(lua_State* lua, int index)
    {
        return readEnum(lua, cursorModes, index);
    }

    void pushWindowMode(lua_State* lua, Settings::WindowMode value)
    {
        pushEnum(lua, windowModes, value);
    }

    Settings::WindowMode readWindowMode(lua_State* lua, int index)
    {
        return readEnum(lua, windowModes, index);
    }

    void pushVSyncMode(lua_State* lua, SDLUtil::VSyncMode value)
    {
        pushEnum(lua, vSyncModes, value);
    }

    SDLUtil::VSyncMode readVSyncMode(lua_State* lua, int index)
    {
        return readEnum(lua, vSyncModes, index);
    }
}
