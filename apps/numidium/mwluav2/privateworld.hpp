#ifndef NUMIDIUM_MWLUAV2_PRIVATEWORLD_HPP
#define NUMIDIUM_MWLUAV2_PRIVATEWORLD_HPP

#include "../mwbase/luamanager.hpp"
#include "activation.hpp"
#include "worldadapter.hpp"

#include <components/esm/fourcc.hpp>
#include <components/network/privatesession.hpp>

namespace ESM
{
    class ESMReader;
    class ESMWriter;
}

namespace Files
{
    class Collections;
}

namespace VFS
{
    class Manager;
}

namespace LuaV2
{
    class Client;
    struct ControlState;

    class PrivateWorld
    {
    public:
        static constexpr unsigned int sIdentityRecord = ESM::fourCC("V2ID");

        PrivateWorld(Client& client, const VFS::Manager& vfs, const Files::Collections& files,
            const std::vector<std::string>& content);

        void begin(ESM::ESMReader* identity = nullptr);
        bool started() const { return mSession.has_value(); }
        void worldReady();
        bool uiPauseRequested() const;
        bool allowTimePassage(std::string_view source);
        bool allowRest();
        void stop();
        void writeIdentity(ESM::ESMWriter& writer) const;
        bool requestActivation(const MWWorld::Ptr& target, const MWWorld::Ptr& actor, ActivationSource source);
        void processActivations();
        MWBase::LuaManager::ActorControls& controls() { return mControls; }
        void updateInput(ControlState& state, std::span<const int> presses);
        std::optional<Movement> sampleMovement(ControlState& state, std::span<const int> presses);
        void afterSimulation(double seconds);
        void preRender(double seconds);

    private:
        std::shared_ptr<const Bundle> readScripts() const;

        MWBase::LuaManager::ActorControls mControls;
        Client& mClient;
        const VFS::Manager& mVfs;
        const Files::Collections& mFiles;
        const std::vector<std::string>& mContent;
        unsigned mInputSession = 0;
        WorldAdapter mAdapter;
        std::optional<Network::PrivateSession> mSession;
        std::vector<PendingActivation> mActivations;
    };
}

#endif
