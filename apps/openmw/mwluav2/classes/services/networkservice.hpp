#ifndef OPENMW_MWLUAV2_CLASSES_SERVICES_NETWORKSERVICE_HPP
#define OPENMW_MWLUAV2_CLASSES_SERVICES_NETWORKSERVICE_HPP

#include "../ui.hpp"

#include <filesystem>

namespace Files
{
    class Collections;
}

namespace LuaV2
{
    class NetworkService
    {
    public:
        NetworkService();
        ~NetworkService();
        void initialize(const Files::Collections& files, const std::vector<std::string>& content,
            const std::filesystem::path& userData);
        void registerService(lua_State* lua, const std::shared_ptr<UiRuntime::Screen>& screen);
        void update(lua_State* lua, float dt);

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
