#include "weatherbindings.hpp"

#include <format>
#include <type_traits>

#include <osg/Vec4f>

#include <components/esm3/loadregn.hpp>
#include <components/lua/util.hpp>
#include <components/misc/color.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/finitevalues.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

#include "../mwbase/environment.hpp"
#include "../mwbase/world.hpp"
#include "../mwworld/cellstore.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/scene.hpp"
#include "../mwworld/weather.hpp"

#include "context.hpp"
#include "nativefunction.hpp"
#include "recordstore.hpp"
#include "types/nativerecord.hpp"

namespace
{
    template <class Cell>
    bool hasWeather(const Cell& cell, bool requireExterior)
    {
        if (requireExterior && !cell.mStore->isQuasiExterior() && !cell.mStore->isExterior())
            return false;
        return MWBase::Environment::get().getWorldScene()->isCellActive(*cell.mStore);
    }

    template <class Getter>
    auto overloadForActiveCell(Getter&& getter, bool requireExterior = true)
    {
        using Result = std::invoke_result_t<Getter>;
        return [=](MWLua::Native::Value value) -> Result {
            if (const auto* cell = MWLua::readLocalCell(value.lua, value.index))
                return hasWeather(*cell, requireExterior) ? getter() : Result{};
            const auto& cell = MWLua::checkObjectOrCell<MWLua::GCell>(value.lua, value.index);
            return hasWeather(cell, requireExterior) ? getter() : Result{};
        };
    }

    template <class T>
    using WeatherGetter = T (MWBase::World::*)() const;

    template <class T>
    auto overloadWeatherGetter(WeatherGetter<T> getter)
    {
        return overloadForActiveCell([=]() -> std::optional<T> {
            const MWBase::World& world = *MWBase::Environment::get().getWorld();
            return (world.*getter)();
        });
    }

    template <class T>
    struct BaseTimeOfDayInterpolator
    {
        using Interpolator = MWWorld::TimeOfDayInterpolator<T>;
        using Getter = Interpolator(MWWorld::Weather::*);

        MWLua::MutableRecord<MWWorld::Weather> mWeather;
        Getter mGetter;

        const Interpolator& find() const { return mWeather.find().*mGetter; }
        Interpolator& find() { return mWeather.find().*mGetter; }
    };

    struct ThunderSoundIds
    {
        MWLua::MutableRecord<MWWorld::Weather> mWeather;

        const std::array<ESM::RefId, 4>& find() const { return mWeather.find().mThunderSoundID; }
        std::array<ESM::RefId, 4>& find() { return mWeather.find().mThunderSoundID; }
    };

    using namespace LuaUtil::Binding;
    using MWLua::Types::DraftTable;
    using MWLua::Types::readField;
    using MWLua::Types::readFinite;

    glm::vec3 readVector(lua_State* lua, int index)
    {
        const glm::vec3 value = readField<glm::vec3>(lua, index);
        return Misc::FiniteVec3f(value);
    }

    template <class T>
    T readInterpolatorValue(lua_State* lua, int index)
    {
        if constexpr (std::is_same_v<T, float>)
            return readFinite<float>(lua, index);
        else
            return readField<Misc::Color>(lua, index).toVec();
    }

    template <class T>
    void setInterpolator(MWWorld::TimeOfDayInterpolator<T>& interpolator, lua_State* lua, int index)
    {
        using Interpolator = BaseTimeOfDayInterpolator<T>;
        if (lua_isnil(lua, index))
            interpolator.blank();
        else if (const auto* other = MWLua::Types::testView<Interpolator>(lua, index))
            interpolator = other->find();
        else
        {
            const DraftTable table(lua, index);
            table.withField("sunrise", [&](lua_State* state, int field) {
                interpolator.setSunriseValue(readInterpolatorValue<T>(state, field));
            });
            table.withField("day",
                [&](lua_State* state, int field) { interpolator.setDayValue(readInterpolatorValue<T>(state, field)); });
            table.withField("sunset", [&](lua_State* state, int field) {
                interpolator.setSunsetValue(readInterpolatorValue<T>(state, field));
            });
            table.withField("night", [&](lua_State* state, int field) {
                interpolator.setNightValue(readInterpolatorValue<T>(state, field));
            });
        }
    }

    void setThunder(MWWorld::Weather& weather, lua_State* lua, int index)
    {
        auto& ids = weather.mThunderSoundID;
        if (const auto* other = MWLua::Types::testView<ThunderSoundIds>(lua, index))
            ids = other->find();
        else
        {
            ids.fill({});
            if (lua_isnil(lua, index))
                return;
            const DraftTable table(lua, index);
            const size_t length = lua_objlen(lua, index);
            if (length > ids.size())
                throw std::runtime_error("cannot specify more than 4 thunder sound ids");
            for (size_t i = 0; i < length; ++i)
            {
                lua_pushinteger(lua, static_cast<int>(LuaUtil::toLuaIndex(i)));
                lua_gettable(lua, index);
                ids[i] = readField<ESM::RefId>(lua, -1);
                lua_pop(lua, 1);
            }
        }
    }
}

namespace MWLua
{
    namespace
    {
        using MWWorld::Weather;
        using Types::beginView;
        using Types::checkView;
        using Types::pushView;

        // WeatherStore contains mutable objects. Keep the setters exposed by the live weather API.
        template <class T, bool LoadScript,
            class Payload = std::conditional_t<LoadScript, MutableRecord<T>, RecordValue<T>>>
        using WeatherFields = Types::RecordFields<T, LoadScript, Payload, true>;

        template <class T, bool Writable, auto Get, auto Set, class Payload>
        void addTimeOfDayField(
            WeatherFields<MWWorld::TimeOfDayInterpolator<T>, Writable, Payload>& record, const char* name)
        {
            using Interpolator = MWWorld::TimeOfDayInterpolator<T>;
            record.template property<[](const Interpolator& value) {
                if constexpr (std::is_same_v<T, float>)
                    return (value.*Get)();
                else
                    return Misc::Color::fromVec((value.*Get)());
            },
                [](Interpolator& value, lua_State* lua, int index) {
                    (value.*Set)(readInterpolatorValue<T>(lua, index));
                }>(name);
        }

        template <class T, bool Writable>
        void addInterpolatorType(lua_State* lua, const char* name)
        {
            using Interpolator = MWWorld::TimeOfDayInterpolator<T>;
            using Payload = std::conditional_t<Writable, BaseTimeOfDayInterpolator<T>, RecordValue<Interpolator>>;
            WeatherFields<Interpolator, Writable, Payload> record(lua, name);
            addTimeOfDayField<T, Writable, &Interpolator::getSunriseValue, &Interpolator::setSunriseValue>(
                record, "sunrise");
            addTimeOfDayField<T, Writable, &Interpolator::getDayValue, &Interpolator::setDayValue>(record, "day");
            addTimeOfDayField<T, Writable, &Interpolator::getSunsetValue, &Interpolator::setSunsetValue>(
                record, "sunset");
            addTimeOfDayField<T, Writable, &Interpolator::getNightValue, &Interpolator::setNightValue>(record, "night");
            record.finish();
        }

        template <auto Member, bool Writable>
        void addInterpolator(WeatherFields<Weather, Writable>& record, const char* name)
        {
            using Interpolator = std::remove_cvref_t<decltype(std::declval<Weather>().*Member)>;
            using T = std::remove_cvref_t<decltype(std::declval<const Interpolator&>().getDayValue())>;
            if constexpr (Writable)
                record.template stackProperty<[](lua_State* lua, const MutableRecord<Weather>& value) {
                    pushView(lua, BaseTimeOfDayInterpolator<T>{ value, Member });
                },
                    [](lua_State* lua, MutableRecord<Weather>& value, int index) {
                        setInterpolator(value.find().*Member, lua, index);
                    }>(name);
            else
                record.template stackProperty<[](lua_State* lua, const RecordValue<Weather>& value) {
                    pushNativeRecord(lua, &(value.mRecord->*Member));
                }>(name);
        }

        void addThunderType(lua_State* lua)
        {
            beginView<ThunderSoundIds>(lua);
            setFunction<+[](lua_State* state) -> int {
                lua_pushinteger(state, static_cast<int>(checkView<ThunderSoundIds>(state).find().size()));
                return 1;
            }>(lua, "__len");
            setFunction<+[](lua_State* state) -> int {
                const auto& ids = checkView<ThunderSoundIds>(state).find();
                const auto slot = checkInteger<unsigned>(state, 2);
                LuaUtil::pushRefId(state, slot > 0 && slot <= ids.size() ? ids[slot - 1] : ESM::RefId{});
                return 1;
            }>(lua, "__index");
            setFunction<+[](lua_State* state) -> int {
                auto& ids = checkView<ThunderSoundIds>(state).find();
                const auto slot = checkInteger<unsigned>(state, 2);
                if (slot == 0 || slot > ids.size())
                    throw std::runtime_error("index out of range");
                ids[slot - 1] = readField<ESM::RefId>(state, 3);
                return 0;
            }>(lua, "__newindex");
            Types::finishArrayView(lua);
        }

        template <auto Member, bool Writable>
        void addPositive(WeatherFields<Weather, Writable>& record, const char* name)
        {
            record.template property<[](const Weather& value) { return value.*Member; },
                [](Weather& weather, lua_State* lua, int index) {
                    const float value = readFinite<float>(lua, index);
                    if (value <= 0.f)
                        throw std::runtime_error("Value must be greater than 0");
                    weather.*Member = value;
                }>(name);
        }

        template <auto Member, bool Writable>
        void addVector(WeatherFields<Weather, Writable>& record, const char* name)
        {
            record.template stackProperty<[](lua_State* lua, const auto& value) {
                const auto& weather = [&]() -> const Weather& {
                    if constexpr (Writable)
                        return value.find();
                    else
                        return *value.mRecord;
                }();
                LuaUtil::pushMathValue(lua, Misc::Convert::toGlm(weather.*Member));
            },
                [](lua_State* lua, auto& value, int index) {
                    const auto vector = Misc::Convert::toOsg(readVector(lua, index));
                    if constexpr (Writable)
                        value.find().*Member = vector;
                    else
                        const_cast<Weather*>(value.mRecord)->*Member = vector;
                }>(name);
        }

        template <auto Member, bool Writable>
        void addPath(WeatherFields<Weather, Writable>& record, const char* name)
        {
            record.template property<[](const Weather& value) -> std::optional<std::string_view> {
                const auto& path = value.*Member;
                if (path.empty())
                    return {};
                return path.view();
            },
                [](Weather& weather, lua_State* lua, int index) {
                    weather.*Member
                        = VFS::Path::toNormalized(lua_isnil(lua, index) ? std::string_view{} : checkString(lua, index));
                }>(name);
        }

        auto getCloudTexture(std::string_view path)
        {
            const auto vfs = MWBase::Environment::get().getResourceSystem()->getVFS();
            return Misc::ResourceHelpers::correctTexturePath(VFS::Path::toNormalized(path), *vfs);
        }

        template <bool Writable>
        void addWeatherType(lua_State* lua)
        {
            WeatherFields<Weather, Writable> record(lua, "Weather");
            using Fog = decltype(Weather::mDL);
            record.idProperty(false, "recordId");
            if constexpr (Writable)
            {
                record.template field<&Weather::mName>("name");
                record.template field<&Weather::mScriptId>("scriptId");
            }
            else
            {
                record.template property<[](const Weather& value) -> const auto& { return value.mName; }>("name");
                record.template property<[](const Weather& value) -> const auto& { return value.mScriptId; }>(
                    "scriptId");
            }
            record.template field<&Weather::mWindSpeed>("windSpeed");
            record.template field<&Weather::mCloudSpeed>("cloudSpeed");
            record.template property<[](const Weather& value) { return value.mCloudTexture.view(); },
                [](Weather& value, lua_State* state, int index) {
                    value.mCloudTexture = getCloudTexture(checkString(state, index));
                }>("cloudTexture");
            addPositive<&Weather::mCloudsMaximumPercent>(record, "cloudsMaximumPercent");
            record.template field<&Weather::mIsStorm>("isStorm");
            addVector<&Weather::mStormDirection>(record, "stormDirection");
            record.template field<&Weather::mGlareView>("glareView");
            record.template field<&Weather::mRainSpeed>("rainSpeed");
            addPositive<&Weather::mRainEntranceSpeed>(record, "rainEntranceSpeed");
            addPath<&Weather::mRainEffect>(record, "rainEffect");
            record.template field<&Weather::mRainMaxRaindrops>("rainMaxRaindrops");
            record.template field<&Weather::mRainDiameter>("rainDiameter");
            record.template field<&Weather::mRainThreshold>("rainThreshold");
            record.template field<&Weather::mRainMaxHeight>("rainMaxHeight");
            record.template field<&Weather::mRainMinHeight>("rainMinHeight");
            record.template field<&Weather::mRainLoopSoundID>("rainLoopSoundID");
            record
                .template property<[](const Weather& value) { return Misc::Color::fromVec(value.mSunDiscSunsetColor); },
                    [](Weather& value, lua_State* state, int index) {
                        value.mSunDiscSunsetColor = readField<Misc::Color>(state, index).toVec();
                    }>("sunDiscSunsetColor");
            record.template field<&Weather::mAmbientLoopSoundID>("ambientLoopSoundID");
            addPath<&Weather::mParticleEffect>(record, "particleEffect");
            record.template field<&Weather::mDL, &Fog::FogFactor>("distantLandFogFactor");
            record.template field<&Weather::mDL, &Fog::FogOffset>("distantLandFogOffset");
            record.template field<&Weather::mTransitionDelta>("transitionDelta");
            record.template field<&Weather::mThunderFrequency>("thunderFrequency");
            record.template field<&Weather::mThunderThreshold>("thunderThreshold");
            record.template field<&Weather::mFlashDecrement>("flashDecrement");
            addVector<&Weather::mStormParticleRotation>(record, "stormParticleRotation");
            record.template field<&Weather::mRipplesEnabled>("hasRipples");
            record.template field<&Weather::mUseTorches>("canUseTorches");
            record.template field<&Weather::mOcclusionEnabled>("isOccluded");
            if constexpr (Writable)
            {
                record.template stackProperty<[](lua_State* state, const MutableRecord<Weather>& value) {
                    pushView(state, ThunderSoundIds{ value });
                },
                    [](lua_State* state, MutableRecord<Weather>& value, int index) {
                        setThunder(value.find(), state, index);
                    }>("thunderSoundID");
                addThunderType(lua);
            }
            else
                record.template stackProperty<[](lua_State* state, const RecordValue<Weather>& value) {
                    const auto& ids = value.mRecord->mThunderSoundID;
                    lua_createtable(state, static_cast<int>(ids.size()), 0);
                    int slot = 1;
                    for (const auto& id : ids)
                    {
                        pushString(state, id.serializeText());
                        lua_rawseti(state, -2, slot++);
                    }
                }>("thunderSoundID");
            addInterpolator<&Weather::mAmbientColor>(record, "ambientColor");
            addInterpolator<&Weather::mFogColor>(record, "fogColor");
            addInterpolator<&Weather::mSkyColor>(record, "skyColor");
            addInterpolator<&Weather::mSunColor>(record, "sunColor");
            addInterpolator<&Weather::mLandFogDepth>(record, "landFogDepth");
            record.finish();
            addInterpolatorType<float, Writable>(lua, "TimeOfDayInterpolatorFloat");
            addInterpolatorType<osg::Vec4f, Writable>(lua, "TimeOfDayInterpolatorColor");
        }
    }

    void pushCoreWeatherBindings(lua_State* lua)
    {
        lua_newtable(lua);
        addWeatherType<false>(lua);

        Native::bind(lua, "changeWeather", [](std::string_view regionId, Native::Value value) {
            ESM::RefId region = ESM::RefId::deserializeText(regionId);
            MWBase::Environment::get().getESMStore()->get<ESM::Region>().find(region);
            const auto* weather = readNativeRecord<Weather>(value.lua, value.index);
            if (!weather)
                throw std::runtime_error("Expected a weather record");
            MWBase::Environment::get().getWorld()->changeWeather(region, weather->mId);
        });

        pushRecordStore<MWWorld::WeatherStore, MWWorld::Weather>(
            lua, MWBase::Environment::get().getWorld()->getAllWeather(), "Weather");
        lua_setfield(lua, -2, "records");

        using Phase = MWRender::MoonState::Phase;
        lua_newtable(lua);
        const auto phase = [lua](const char* key, Phase value) {
            Native::push(lua, value);
            lua_setfield(lua, -2, key);
        };
        phase("Full", Phase::Full);
        phase("WaningGibbous", Phase::WaningGibbous);
        phase("ThirdQuarter", Phase::ThirdQuarter);
        phase("WaningCrescent", Phase::WaningCrescent);
        phase("New", Phase::New);
        phase("WaxingCrescent", Phase::WaxingCrescent);
        phase("FirstQuarter", Phase::FirstQuarter);
        phase("WaxingGibbous", Phase::WaxingGibbous);
        LuaUtil::wrapReadOnly(lua, true);
        lua_setfield(lua, -2, "MOON_PHASE");

        using Native::setFunction;
        setFunction<+[](lua_State* state) -> int {
            const auto get
                = overloadForActiveCell([] { return MWBase::Environment::get().getWorld()->getCurrentWeather(); });
            pushRecord(state, get(Native::Value(state, 1)));
            return 1;
        }>(lua, "getCurrent");
        setFunction<+[](lua_State* state) -> int {
            const auto get
                = overloadForActiveCell([] { return MWBase::Environment::get().getWorld()->getNextWeather(); });
            pushRecord(state, get(Native::Value(state, 1)));
            return 1;
        }>(lua, "getNext");
        Native::bind(lua, "getTransition", overloadWeatherGetter(&MWBase::World::getWeatherTransition));
        Native::bind(lua, "getCurrentSunLightDirection",
            overloadForActiveCell(
                []() -> std::optional<glm::vec4> {
                    osg::Vec4f sunPos = MWBase::Environment::get().getWorld()->getSunLightPosition();
                    sunPos.normalize();
                    return Misc::Convert::toGlm(-sunPos);
                },
                false));
        Native::bind(lua, "getCurrentSunVisibility", overloadWeatherGetter(&MWBase::World::getSunVisibility));
        Native::bind(lua, "getCurrentSunPercentage", overloadWeatherGetter(&MWBase::World::getSunPercentage));
        Native::bind(lua, "getCurrentWindSpeed", overloadWeatherGetter(&MWBase::World::getWindSpeed));
        Native::bind(lua, "getCurrentStormDirection", overloadForActiveCell([]() -> std::optional<glm::vec3> {
            return Misc::Convert::toGlm(MWBase::Environment::get().getWorld()->getStormDirection());
        }));
        setFunction<+[](lua_State* state) -> int {
            const auto get = overloadForActiveCell([]() -> std::optional<std::vector<MWWorld::Moon>> {
                return MWBase::Environment::get().getWorld()->getCurrentMoons();
            });
            const auto moons = get(Native::Value(state, 1));
            if (!moons)
            {
                lua_pushnil(state);
                return 1;
            }
            lua_newtable(state);
            int index = 1;
            for (const MWWorld::Moon& moon : *moons)
            {
                lua_newtable(state);
                Native::push(state, moon.mName);
                lua_setfield(state, -2, "name");
                Native::push(state, moon.mPhase);
                lua_setfield(state, -2, "phase");
                Native::push(state, moon.mPhaseValue);
                lua_setfield(state, -2, "phaseValue");
                Native::push(state, moon.mAlpha);
                lua_setfield(state, -2, "alpha");
                LuaUtil::wrapReadOnly(state);
                lua_rawseti(state, -2, index++);
            }
            LuaUtil::wrapReadOnly(state);
            return 1;
        }>(lua, "getCurrentMoons");
        LuaUtil::wrapReadOnly(lua);
    }

    MWWorld::Weather tableToWeather(lua_State* lua, int index)
    {
        const DraftTable draft(lua, index);
        auto weather = draft.fromTemplate<Weather>();
        draft.assign("name", weather.mName);
        draft.assign("scriptId", weather.mScriptId);
        draft.assign("windSpeed", weather.mWindSpeed);
        draft.assign("cloudSpeed", weather.mCloudSpeed);
        if (const auto cloudTexture = draft.get<std::string_view>("cloudTexture"))
            weather.mCloudTexture = getCloudTexture(*cloudTexture);
        draft.assign("cloudsMaximumPercent", weather.mCloudsMaximumPercent);
        if (weather.mCloudsMaximumPercent <= 0.f)
            throw std::runtime_error("cloudsMaximumPercent must be greater than 0");
        draft.assign("isStorm", weather.mIsStorm);
        draft.withField("stormDirection", [&](lua_State* state, int field) {
            weather.mStormDirection = Misc::Convert::toOsg(readVector(state, field));
        });
        draft.assign("glareView", weather.mGlareView);
        draft.assign("rainSpeed", weather.mRainSpeed);
        draft.assign("rainEntranceSpeed", weather.mRainEntranceSpeed);
        if (weather.mRainEntranceSpeed <= 0.f)
            throw std::runtime_error("rainEntranceSpeed must be greater than 0");
        if (auto rainEffect = draft.get<std::string_view>("rainEffect"))
            weather.mRainEffect = VFS::Path::toNormalized(*rainEffect);
        draft.assign("rainMaxRaindrops", weather.mRainMaxRaindrops);
        draft.assign("rainDiameter", weather.mRainDiameter);
        draft.assign("rainThreshold", weather.mRainThreshold);
        draft.assign("rainMaxHeight", weather.mRainMaxHeight);
        draft.assign("rainMinHeight", weather.mRainMinHeight);
        draft.assign("rainLoopSoundID", weather.mRainLoopSoundID);
        if (const auto color = draft.get<Misc::Color>("sunDiscSunsetColor"))
            weather.mSunDiscSunsetColor = color->toVec();
        draft.assign("ambientLoopSoundID", weather.mAmbientLoopSoundID);
        if (auto particleEffect = draft.get<std::string_view>("particleEffect"))
            weather.mParticleEffect = VFS::Path::toNormalized(*particleEffect);
        draft.assign("distantLandFogFactor", weather.mDL.FogFactor);
        draft.assign("distantLandFogOffset", weather.mDL.FogOffset);
        draft.withField("thunderSoundID", [&](lua_State* state, int field) { setThunder(weather, state, field); });
        draft.withField(
            "ambientColor", [&](lua_State* state, int field) { setInterpolator(weather.mAmbientColor, state, field); });
        draft.withField(
            "fogColor", [&](lua_State* state, int field) { setInterpolator(weather.mFogColor, state, field); });
        draft.withField(
            "skyColor", [&](lua_State* state, int field) { setInterpolator(weather.mSkyColor, state, field); });
        draft.withField(
            "sunColor", [&](lua_State* state, int field) { setInterpolator(weather.mSunColor, state, field); });
        draft.withField(
            "landFogDepth", [&](lua_State* state, int field) { setInterpolator(weather.mLandFogDepth, state, field); });
        draft.assign("transitionDelta", weather.mTransitionDelta);
        draft.assign("thunderFrequency", weather.mThunderFrequency);
        draft.assign("thunderThreshold", weather.mThunderThreshold);
        draft.assign("flashDecrement", weather.mFlashDecrement);
        draft.withField("stormParticleRotation", [&](lua_State* state, int field) {
            weather.mStormParticleRotation = Misc::Convert::toOsg(readVector(state, field));
        });
        draft.assign("hasRipples", weather.mRipplesEnabled);
        draft.assign("canUseTorches", weather.mUseTorches);
        draft.assign("isOccluded", weather.mOcclusionEnabled);
        return weather;
    }

    void addMutableWeatherType(lua_State* lua)
    {
        addWeatherType<true>(lua);
    }

    const MWWorld::Weather& MutableRecord<MWWorld::Weather>::find() const
    {
        return *mStore.find(mId);
    }

    MWWorld::Weather& MutableRecord<MWWorld::Weather>::find()
    {
        return *const_cast<MWWorld::Weather*>(mStore.find(mId));
    }
}
