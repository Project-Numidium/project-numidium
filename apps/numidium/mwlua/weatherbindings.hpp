#ifndef MWLUA_WEATHERBINDINGS_H
#define MWLUA_WEATHERBINDINGS_H

struct lua_State;

#include "contentbindings.hpp"

namespace MWWorld
{
    class Weather;
    class WeatherStore;
}

namespace MWLua
{
    template <>
    struct MutableRecord<MWWorld::Weather>
    {
        MWWorld::WeatherStore& mStore;
        ESM::RefId mId;

        const MWWorld::Weather& find() const;
        MWWorld::Weather& find();
    };

    struct Context;

    void pushCoreWeatherBindings(lua_State* lua);

    MWWorld::Weather tableToWeather(lua_State* lua, int index);

    void addMutableWeatherType(lua_State* lua);
}

#endif // MWLUA_WEATHERBINDINGS_H
