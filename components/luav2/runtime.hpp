#ifndef NUMIDIUM_COMPONENTS_LUAV2_RUNTIME_H
#define NUMIDIUM_COMPONENTS_LUAV2_RUNTIME_H

#include "script.hpp"

#include <functional>
#include <memory>
#include <string_view>

struct lua_State;

namespace LuaV2
{
    struct Bundle;
    class World;
    class WorldBindings;
    struct Interaction;
    struct Source;
    class RuntimeSignal;

    // One VM per application client or world server. All calls run on the owning thread.
    class Runtime
    {
    public:
        Runtime(Role role, std::shared_ptr<const Bundle> scripts);
        // A scope shares its parent's VM and role, but has its own services, modules and lifetime.
        Runtime(Runtime& parent, std::shared_ptr<const Bundle> scripts);
        ~Runtime();
        Runtime(const Runtime&) = delete;
        Runtime& operator=(const Runtime&) = delete;

        // Before start(), populate a new service table at the top of the stack.
        // The callback runs immediately and only for the requested role.
        void registerService(Role role, const char* name, const std::function<void(lua_State*)>& populate);
        WorldBindings& bindWorld(std::shared_ptr<World> world, std::string_view localPlayer);
        WorldBindings* worldBindings() const;
        void copyGameRecords(lua_State* lua) const;
        void copyWorldServices(lua_State* lua) const;
        const Interaction* localInteraction() const;
        RuntimeSignal& createSignal();
        RuntimeSignal& stopping();

        using Bindings = std::function<void(lua_State*, int require)>;
        void start();
        // Start one trusted application entry with its own Numidium table. The factory pushes that table.
        void startEntry(const Source& entry, const Bindings& bindings);
        void withState(const std::function<void(lua_State*)>& function);
        bool busy() const;
        void dispatchWorldEvents();
        void step(double seconds);

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
