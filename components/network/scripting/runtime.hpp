#ifndef OPENMW_NETWORK_SCRIPTING_RUNTIME_H
#define OPENMW_NETWORK_SCRIPTING_RUNTIME_H

#include "../identity.hpp"

#include <memory>
#include <optional>

namespace Network::Scripting
{
    struct Bundle;

    // A world runs one server VM. An admitted game client runs a separate VM for its character.
    class Runtime
    {
    public:
        Runtime(std::shared_ptr<const Bundle> scripts, WorldId world, std::optional<CharacterId> localCharacter = {});
        ~Runtime();
        Runtime(const Runtime&) = delete;
        Runtime& operator=(const Runtime&) = delete;

        void step(double seconds);
        void playerJoined(CharacterId character);
        void playerLeft(CharacterId character);

    private:
        struct Impl;
        std::unique_ptr<Impl> mImpl;
    };
}

#endif
