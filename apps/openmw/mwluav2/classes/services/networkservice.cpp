#include "networkservice.hpp"

#ifdef OPENMW_NETWORK_ENABLED
#include "../../bindingcontext.hpp"

#include <components/files/collections.hpp>
#include <components/misc/pathhelpers.hpp>
#include <components/network/session.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;

    namespace
    {
        int host(lua_State* lua);
        int getWorldId(lua_State* lua);
        int join(lua_State* lua);
        int disconnect(lua_State* lua);
        int isConnecting(lua_State* lua);
        int isConnected(lua_State* lua);
        int isHosting(lua_State* lua);
    }

    struct NetworkService::Impl
    {
        Impl(std::vector<std::filesystem::path> content, const std::filesystem::path& userData)
            : mSession(std::move(content), userData)
        {
        }

        Network::Session mSession;
        std::vector<std::weak_ptr<UiRuntime::Screen>> mScreens;
    };

    NetworkService::NetworkService() = default;
    NetworkService::~NetworkService() = default;

    void NetworkService::initialize(
        const Files::Collections& files, const std::vector<std::string>& content, const std::filesystem::path& userData)
    {
        if (mImpl)
            throw std::logic_error("Network service is already initialized");
        std::vector<std::filesystem::path> paths;
        for (const auto& name : content)
        {
            // main.cpp prepends this engine resource to the user's ordered plugin list.
            if (paths.empty() && name == "builtin.omwscripts")
                continue;
            paths.push_back(files.getCollection(Misc::getFileExtension(name)).getPath(name));
        }
        mImpl = std::make_unique<Impl>(std::move(paths), userData);
    }

    void NetworkService::registerService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen)
    {
        if (!mImpl)
            return;
        mImpl->mScreens.emplace_back(screen);
        auto& context = getBindingContext(*screen);
        auto& session = mImpl->mSession;
        lua_newtable(lua);
        lua_pushlightuserdata(lua, &session);
        setFunction<host>(lua, "Host", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<getWorldId>(lua, "GetWorldId", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<join>(lua, "Join", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<disconnect>(lua, "Disconnect", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<isConnecting>(lua, "IsConnecting", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<isConnected>(lua, "IsConnected", 1);
        lua_pushlightuserdata(lua, &session);
        setFunction<isHosting>(lua, "IsHosting", 1);

        const auto addSignal = [&](const char* name, std::shared_ptr<Signal>& signal) {
            signal = std::make_shared<Signal>();
            pushUserdata(lua, signalType, SignalHandle{ screen, signal });
            lua_setfield(lua, -2, name);
        };
        addSignal("Connected", context.mConnected);
        addSignal("ConnectionFailed", context.mConnectionFailed);
        addSignal("Disconnected", context.mDisconnected);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "NetworkService");
    }

    namespace
    {
        Network::Session& session(lua_State* lua)
        {
            return *static_cast<Network::Session*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        int host(lua_State* lua)
        {
            std::optional<Network::WorldId> worldId;
            if (!lua_isnoneornil(lua, 4))
            {
                worldId = Network::WorldId::parse(checkString(lua, 4));
                if (!worldId)
                    throw std::invalid_argument("Expected a world UUID");
            }
            session(lua).host(checkInteger<std::uint16_t>(lua, 2), std::string(checkString(lua, 3)), worldId);
            return 0;
        }

        int getWorldId(lua_State* lua)
        {
            if (const auto assignment = session(lua).assignment())
                pushString(lua, assignment->mWorld.toString());
            else
                lua_pushnil(lua);
            return 1;
        }

        int join(lua_State* lua)
        {
            session(lua).join(checkString(lua, 2), checkInteger<std::uint16_t>(lua, 3));
            return 0;
        }

        int disconnect(lua_State* lua)
        {
            session(lua).disconnect();
            return 0;
        }

        int isConnecting(lua_State* lua)
        {
            lua_pushboolean(lua, session(lua).isConnecting());
            return 1;
        }

        int isConnected(lua_State* lua)
        {
            lua_pushboolean(lua, session(lua).isConnected());
            return 1;
        }

        int isHosting(lua_State* lua)
        {
            lua_pushboolean(lua, session(lua).isHosting());
            return 1;
        }
    }

    void NetworkService::update(lua_State* lua)
    {
        if (!mImpl)
            return;
        const auto event = mImpl->mSession.poll();
        if (!event)
            return;

        using Type = Network::Session::Event::Type;
        std::erase_if(mImpl->mScreens, [](const auto& entry) { return entry.expired(); });
        const auto screens = mImpl->mScreens;
        for (const auto& entry : screens)
        {
            const auto screen = entry.lock();
            if (!screen)
                continue;
            auto& context = getBindingContext(*screen);
            if (!context.valid(lua))
                continue;
            switch (event->mType)
            {
                case Type::Connected:
                    context.mConnected->emit(lua);
                    break;
                case Type::ConnectionFailed:
                    context.mConnectionFailed->emit(lua, event->mReason);
                    break;
                case Type::Disconnected:
                    context.mDisconnected->emit(lua, event->mReason);
                    break;
            }
        }
    }
}
#else
namespace LuaV2
{
    struct NetworkService::Impl
    {
    };
    NetworkService::NetworkService() = default;
    NetworkService::~NetworkService() = default;
    void NetworkService::initialize(
        const Files::Collections&, const std::vector<std::string>&, const std::filesystem::path&)
    {
    }
    void NetworkService::registerService(lua_State*, const std::shared_ptr<UiRuntime::Screen>&) {}
    void NetworkService::update(lua_State*) {}
}
#endif
