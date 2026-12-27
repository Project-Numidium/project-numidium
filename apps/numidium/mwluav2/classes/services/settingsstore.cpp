#include "settingsstore.hpp"

#include "../../enums/enums.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

#include <components/l10n/manager.hpp>
#include <components/lua/binding.hpp>
#include <components/settings/settings.hpp>
#include <components/settings/values.hpp>

#include "../../../mwbase/environment.hpp"
#include "../../../mwbase/inputmanager.hpp"
#include "../../../mwbase/mechanicsmanager.hpp"
#include "../../../mwbase/soundmanager.hpp"
#include "../../../mwbase/world.hpp"
#include "../../../mwgui/windowmanagerimp.hpp"

namespace LuaV2
{
    namespace
    {
        using namespace LuaUtil::Binding;

        enum class LocaleSlot
        {
            Primary,
            Secondary,
        };

        struct TextureFiltering
        {
        };

        struct Setting
        {
            std::string_view mGroup;
            std::string_view mName;
            std::string_view mCategory;
            std::string_view mKey;
            std::variant<bool, int, float, LocaleSlot, Resolution, Settings::WindowMode, SDLUtil::VSyncMode,
                TextureFiltering, std::string_view>
                mType;
        };

        constexpr std::array settings{
            Setting{ "Audio", "Master", "Sound", "master volume", 0.f },
            Setting{ "Audio", "Voice", "Sound", "voice volume", 0.f },
            Setting{ "Audio", "Effects", "Sound", "sfx volume", 0.f },
            Setting{ "Audio", "Footsteps", "Sound", "footsteps volume", 0.f },
            Setting{ "Audio", "Music", "Sound", "music volume", 0.f },
            Setting{ "Interface", "MenuOpacity", "GUI", "menu transparency", 0.f },
            Setting{ "Interface", "TooltipDelay", "GUI", "tooltip delay", 0.f },
            Setting{ "Interface", "Subtitles", "GUI", "subtitles", false },
            Setting{ "Interface", "Crosshair", "HUD", "crosshair", false },
            Setting{ "Interface", "HitFader", "GUI", "hit fader", false },
            Setting{ "Interface", "MouseEmulationCursor", "HUD", "mouse emulation cursor", false },
            Setting{ "Gameplay", "AllowStealingFromKnockedOutActors", "Game",
                "always allow stealing from knocked out actors", false },
            Setting{ "Gameplay", "ShowOwned", "Game", "show owned", 0 },
            Setting{ "Gameplay", "HighlightOwnedItems", "Game", "highlight owned items", false },
            Setting{ "Gameplay", "ShowEnchantChance", "Game", "show enchant chance", false },
            Setting{ "Gameplay", "ShowEffectDuration", "Game", "show effect duration", false },
            Setting{ "Gameplay", "ShowMeleeInfo", "Game", "show melee info", false },
            Setting{ "Gameplay", "ShowProjectileDamage", "Game", "show projectile damage", false },
            Setting{ "Gameplay", "Difficulty", "Game", "difficulty", 0 },
            Setting{ "Gameplay", "ActorsProcessingRange", "Game", "actors processing range", 0 },
            Setting{ "Gameplay", "Autosave", "Saves", "autosave", false },
            Setting{ "Gameplay", "BestAttack", "Game", "best attack", false },
            Setting{ "Input", "InvertXAxis", "Input", "invert x axis", false },
            Setting{ "Input", "InvertYAxis", "Input", "invert y axis", false },
            Setting{ "Input", "CameraYMultiplier", "Input", "camera y multiplier", 0.f },
            Setting{ "Input", "CameraSensitivity", "Input", "camera sensitivity", 0.f },
            Setting{ "Input", "EnableController", "Input", "enable controller", false },
            Setting{ "Language", "PrimaryLanguage", "General", "preferred locales", LocaleSlot::Primary },
            Setting{ "Language", "SecondaryLanguage", "General", "preferred locales", LocaleSlot::Secondary },
            Setting{ "Language", "GmstOverridesL10n", "General", "gmst overrides l10n", false },
            Setting{ "Video", "Resolution", "Video", "resolution x", Resolution{} },
            Setting{ "Video", "WindowMode", "Video", "window mode", Settings::WindowMode::Windowed },
            Setting{ "Video", "VSyncMode", "Video", "vsync mode", SDLUtil::VSyncMode::Disabled },
            Setting{ "Video", "WindowBorder", "Video", "window border", false },
            Setting{ "Video", "Gamma", "Video", "gamma", 0.f },
            Setting{ "Camera", "FieldOfView", "Camera", "field of view", 0.f },
            Setting{ "Camera", "ViewingDistance", "Camera", "viewing distance", 0.f },
            Setting{ "Graphics", "PostProcessing", "Post Processing", "enabled", false },
            Setting{ "Graphics", "TextureFiltering", "General", "texture mipmap", TextureFiltering{} },
            Setting{ "Graphics", "Anisotropy", "General", "anisotropy", 0 },
            Setting{ "Terrain", "DistantTerrain", "Terrain", "distant terrain", false },
            Setting{ "Terrain", "ObjectPaging", "Terrain", "object paging", false },
            Setting{ "Terrain", "ObjectPagingActiveGrid", "Terrain", "object paging active grid", false },
            Setting{ "Terrain", "ObjectPagingMinSize", "Terrain", "object paging min size", 0.f },
            Setting{ "Water", "Shader", "Water", "shader", false },
            Setting{ "Water", "Refraction", "Water", "refraction", false },
            Setting{ "Water", "SunlightScattering", "Water", "sunlight scattering", false },
            Setting{ "Water", "WobblyShores", "Water", "wobbly shores", false },
            Setting{ "Water", "TextureSize", "Water", "rtt size", 0 },
            Setting{ "Water", "ReflectionDetail", "Water", "reflection detail", 0 },
            Setting{ "Water", "RainRippleDetail", "Water", "rain ripple detail", 0 },
            Setting{ "Lighting", "ClusteredLighting", "Shaders", "clustered lighting", false },
            Setting{ "Lighting", "ForcePerPixelLighting", "Shaders", "force per pixel lighting", false },
            Setting{ "Lighting", "ParticlePointLighting", "Shaders", "particle point lighting", false },
            Setting{ "Lighting", "ClampLighting", "Shaders", "clamp lighting", false },
            Setting{ "Lighting", "MatchSunlightToSun", "Shaders", "match sunlight to sun", false },
            Setting{ "Lighting", "ClassicFalloff", "Shaders", "classic falloff", false },
            Setting{ "Lighting", "MaxLights", "Shaders", "max lights", 0 },
            Setting{ "Lighting", "MaximumLightDistance", "Shaders", "maximum light distance", 0.f },
            Setting{ "Lighting", "LightRadiusMultiplier", "Shaders", "light radius multiplier", 0.f },
            Setting{ "Lighting", "MinimumInteriorBrightness", "Shaders", "minimum interior brightness", 0.f },
            Setting{ "Lighting", "LightFadeStart", "Shaders", "light fade start", 0.f },
            Setting{ "Shadows", "ActorShadows", "Shadows", "actor shadows", false },
            Setting{ "Shadows", "PlayerShadows", "Shadows", "player shadows", false },
            Setting{ "Shadows", "TerrainShadows", "Shadows", "terrain shadows", false },
            Setting{ "Shadows", "ObjectShadows", "Shadows", "object shadows", false },
            Setting{ "Shadows", "IndoorShadows", "Shadows", "enable indoor shadows", false },
            Setting{ "Shadows", "ComputeSceneBounds", "Shadows", "compute scene bounds", std::string_view{} },
            Setting{ "Shadows", "ShadowMapResolution", "Shadows", "shadow map resolution", 0 },
            Setting{ "Shadows", "MaximumShadowMapDistance", "Shadows", "maximum shadow map distance", 0.f },
        };

        template <class T>
        void store(Settings::SettingValue<T>& setting, const T& value, Settings::CategorySettingVector& changed)
        {
            const T before = setting.get();
            setting.set(value);
            if (setting.get() != before)
                changed.emplace(setting.mCategory, setting.mName);
        }
    }

    std::size_t findSetting(std::string_view group, std::string_view name)
    {
        for (std::size_t i = 0; i < settings.size(); ++i)
            if (settings[i].mGroup == group && settings[i].mName == name)
                return i;
        throw std::runtime_error(std::format("Unknown setting '{}.{}'", group, name));
    }

    SettingValue readAppliedSetting(std::size_t index)
    {
        const auto& setting = settings[index];
        return std::visit(
            [&setting](auto type) -> SettingValue {
                if constexpr (std::is_same_v<decltype(type), LocaleSlot>)
                {
                    const auto& locales = Settings::general().mPreferredLocales.get();
                    if (type == LocaleSlot::Primary)
                        return locales.empty() ? std::string("en") : locales.front();
                    if (locales.size() > 1 && !locales[1].empty())
                        return locales[1];
                    return std::monostate{};
                }
                else if constexpr (std::is_same_v<decltype(type), Resolution>)
                    return Resolution{ Settings::video().mResolutionX, Settings::video().mResolutionY };
                else if constexpr (std::is_same_v<decltype(type), TextureFiltering>)
                {
                    const auto& general = Settings::general();
                    if (general.mTextureMagFilter.get() == "linear" && general.mTextureMinFilter.get() == "linear")
                    {
                        if (general.mTextureMipmap.get() == "linear")
                            return std::string("Trilinear");
                        if (general.mTextureMipmap.get() == "nearest")
                            return std::string("Bilinear");
                    }
                    return std::string("Custom");
                }
                else if constexpr (std::is_same_v<decltype(type), std::string_view>)
                    return Settings::get<std::string>(setting.mCategory, setting.mKey).get();
                else
                    return Settings::get<decltype(type)>(setting.mCategory, setting.mKey).get();
            },
            setting.mType);
    }

    void pushSettingValue(lua_State* lua, const SettingValue& value)
    {
        std::visit(
            [lua](const auto& item) {
                using T = std::decay_t<decltype(item)>;
                if constexpr (std::is_same_v<T, bool>)
                    lua_pushboolean(lua, item);
                else if constexpr (std::is_same_v<T, int>)
                    lua_pushinteger(lua, item);
                else if constexpr (std::is_same_v<T, std::string>)
                    pushString(lua, item);
                else if constexpr (std::is_same_v<T, std::monostate>)
                    lua_pushnil(lua);
                else if constexpr (std::is_same_v<T, Resolution>)
                    pushResolution(lua, item);
                else if constexpr (std::is_same_v<T, Settings::WindowMode>)
                    pushWindowMode(lua, item);
                else if constexpr (std::is_same_v<T, SDLUtil::VSyncMode>)
                    pushVSyncMode(lua, item);
                else
                    lua_pushnumber(lua, item);
            },
            value);
    }

    SettingValue SettingsStore::read(std::size_t index) const
    {
        const auto pending = mPending.find(index);
        return pending == mPending.end() ? readAppliedSetting(index) : pending->second;
    }

    void SettingsStore::queueWrite(lua_State* lua, std::size_t index, int valueIndex)
    {
        const auto& setting = settings[index];
        const auto value = std::visit(
            [&](auto type) -> SettingValue {
                if constexpr (std::is_same_v<decltype(type), bool>)
                    return checkBoolean(lua, valueIndex);
                else if constexpr (std::is_same_v<decltype(type), int>)
                    return checkInteger<int>(lua, valueIndex);
                else if constexpr (std::is_same_v<decltype(type), LocaleSlot>)
                {
                    if (type == LocaleSlot::Secondary && lua_isnil(lua, valueIndex))
                        return std::monostate{};
                    const auto code = checkString(lua, valueIndex);
                    const auto locales = MWBase::Environment::get().getL10nManager()->getAvailableLocales();
                    if (!std::ranges::binary_search(locales, code))
                        throw std::runtime_error(std::format("Unknown language '{}'", code));
                    return std::string(code);
                }
                else if constexpr (std::is_same_v<decltype(type), Resolution>)
                {
                    luaL_checktype(lua, valueIndex, LUA_TTABLE);
                    lua_rawgetfield(lua, valueIndex, "Width");
                    const int width = checkInteger<int>(lua, -1);
                    lua_pop(lua, 1);
                    lua_rawgetfield(lua, valueIndex, "Height");
                    const int height = checkInteger<int>(lua, -1);
                    lua_pop(lua, 1);
                    if (width <= 0 || height <= 0)
                        throw std::runtime_error("Resolution dimensions must be positive");
                    return Resolution{ width, height };
                }
                else if constexpr (std::is_same_v<decltype(type), Settings::WindowMode>)
                    return readWindowMode(lua, valueIndex);
                else if constexpr (std::is_same_v<decltype(type), SDLUtil::VSyncMode>)
                    return readVSyncMode(lua, valueIndex);
                else if constexpr (std::is_same_v<decltype(type), TextureFiltering>)
                {
                    const auto filter = checkString(lua, valueIndex);
                    if (filter != "Bilinear" && filter != "Trilinear")
                        throw std::runtime_error("Expected Bilinear or Trilinear texture filtering");
                    return std::string(filter);
                }
                else if constexpr (std::is_same_v<decltype(type), std::string_view>)
                {
                    const auto method = checkString(lua, valueIndex);
                    if (method != "bounds" && method != "primitives" && method != "none")
                        throw std::runtime_error("Invalid shadow bounds method");
                    return std::string(method);
                }
                else
                {
                    const double number = checkNumber(lua, valueIndex);
                    if (!std::isfinite(number) || std::abs(number) > std::numeric_limits<float>::max())
                        throw std::runtime_error("Expected a finite setting value");
                    if (setting.mGroup == "Audio" && (number < 0 || number > 1))
                        throw std::runtime_error("Audio volume must be between 0 and 1");
                    return static_cast<float>(number);
                }
            },
            setting.mType);
        mPending.insert_or_assign(index, value);
    }

    void SettingsStore::resetLighting()
    {
        std::erase_if(mPending, [](const auto& entry) { return settings[entry.first].mGroup == "Lighting"; });
        mResetLighting = true;
    }

    void SettingsStore::apply()
    {
        if (mPending.empty() && !mSaveRequested && !mResetLighting)
            return;
        Settings::CategorySettingVector changed;
        Settings::CategorySettingVector restartSettings;
        if (std::exchange(mResetLighting, false))
        {
            for (const auto& setting : settings)
            {
                if (setting.mGroup != "Lighting")
                    continue;
                std::visit(
                    [&](auto type) {
                        if constexpr (std::is_arithmetic_v<decltype(type)>)
                        {
                            auto& stored = Settings::get<decltype(type)>(setting.mCategory, setting.mKey);
                            const auto before = stored.get();
                            stored.reset();
                            if (stored.get() != before)
                                changed.emplace(setting.mCategory, setting.mKey);
                        }
                    },
                    setting.mType);
            }
        }
        std::optional<std::vector<std::string>> locales;
        std::optional<Resolution> resolution;
        bool updateShadows = false;
        for (const auto& [index, value] : std::exchange(mPending, {}))
        {
            const auto& setting = settings[index];
            if (const auto* slot = std::get_if<LocaleSlot>(&setting.mType))
            {
                if (!locales)
                    locales = Settings::general().mPreferredLocales.get();
                if (locales->empty())
                    locales->emplace_back("en");
                if (*slot == LocaleSlot::Primary)
                    locales->front() = std::get<std::string>(value);
                else if (const auto* code = std::get_if<std::string>(&value))
                {
                    if (locales->size() == 1)
                        locales->push_back(*code);
                    else
                        (*locales)[1] = *code;
                }
                else
                    locales->resize(1);
                continue;
            }
            std::visit(
                [&](auto type, const SettingValue& input) {
                    if constexpr (std::is_same_v<decltype(type), LocaleSlot>)
                        return;
                    else if constexpr (std::is_same_v<decltype(type), Resolution>)
                        resolution = std::get<Resolution>(input);
                    else if constexpr (std::is_same_v<decltype(type), TextureFiltering>)
                    {
                        auto& general = Settings::general();
                        store(general.mTextureMagFilter, std::string("linear"), changed);
                        store(general.mTextureMinFilter, std::string("linear"), changed);
                        store(general.mTextureMipmap,
                            std::string(std::get<std::string>(input) == "Trilinear" ? "linear" : "nearest"), changed);
                    }
                    else if constexpr (std::is_same_v<decltype(type), std::string_view>)
                        store(Settings::get<std::string>(setting.mCategory, setting.mKey), std::get<std::string>(input),
                            changed);
                    else
                    {
                        auto& updates = setting.mGroup == "Terrain" ? mTerrainChanges
                            : setting.mGroup == "Language"         ? restartSettings
                                                                  : changed;
                        store(Settings::get<decltype(type)>(setting.mCategory, setting.mKey),
                            std::get<decltype(type)>(input), updates);
                        if (setting.mGroup == "Shadows" && setting.mKey != "enable indoor shadows"
                            && std::is_same_v<decltype(type), bool>)
                            updateShadows = true;
                    }
                },
                setting.mType, value);
        }
        auto& video = Settings::video();
        if (video.mWindowMode.get() == Settings::WindowMode::Fullscreen
            && (resolution || changed.contains({ "Video", "window mode" })))
        {
            const auto modes = getDisplayModes();
            const Resolution requested = resolution.value_or(Resolution{ video.mResolutionX, video.mResolutionY });
            if (!modes.empty() && std::ranges::find(modes, requested) == modes.end())
                resolution = modes.front();
        }
        if (resolution && video.mWindowMode.get() != Settings::WindowMode::WindowedFullscreen)
        {
            store(video.mResolutionX, resolution->mWidth, changed);
            store(video.mResolutionY, resolution->mHeight, changed);
        }
        if (updateShadows)
        {
            auto& shadows = Settings::shadows();
            store(shadows.mEnableShadows,
                shadows.mActorShadows || shadows.mPlayerShadows || shadows.mTerrainShadows || shadows.mObjectShadows,
                changed);
        }
        if (locales && *locales != Settings::general().mPreferredLocales.get())
        {
            Settings::general().mPreferredLocales.set(*locales);
            restartSettings.emplace("General", "preferred locales");
        }
        // Update widgets immediately, but rebuild terrain only once when the edits are confirmed.
        Settings::Manager::resetPendingChanges(mTerrainChanges);
        if (mSaveRequested)
            changed.merge(mTerrainChanges);
        // The localization manager reads these preferences at startup.
        Settings::Manager::resetPendingChanges(restartSettings);
        auto& env = MWBase::Environment::get();
        if (!changed.empty())
        {
            env.getWorld()->processChangedSettings(changed);
            env.getSoundManager()->processChangedSettings(changed);
            env.getWindowManager()->processChangedSettings(changed);
            env.getInputManager()->processChangedSettings(changed);
            env.getMechanicsManager()->processChangedSettings(changed);
            Settings::Manager::resetPendingChanges(changed);
        }
        if (std::exchange(mSaveRequested, false))
            static_cast<MWGui::WindowManager&>(*env.getWindowManager()).saveUserSettings();
    }
}
