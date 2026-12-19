#include "privateworld.hpp"

#include <components/esm3/esmreader.hpp>
#include <components/esm3/esmwriter.hpp>
#include <components/esm3/loadalch.hpp>
#include <components/esm3/loadappa.hpp>
#include <components/esm3/loadarmo.hpp>
#include <components/esm3/loadbook.hpp>
#include <components/esm3/loadclot.hpp>
#include <components/esm3/loadcrea.hpp>
#include <components/esm3/loadench.hpp>
#include <components/esm3/loadingr.hpp>
#include <components/esm3/loadligh.hpp>
#include <components/esm3/loadlock.hpp>
#include <components/esm3/loadmgef.hpp>
#include <components/esm3/loadmisc.hpp>
#include <components/esm3/loadprob.hpp>
#include <components/esm3/loadrepa.hpp>
#include <components/esm3/loadspel.hpp>
#include <components/esm3/loadweap.hpp>
#include <components/esmloader/recordloader.hpp>
#include <components/files/collections.hpp>
#include <components/luav2/morrowindrecords.hpp>
#include <components/luav2/bundle.hpp>
#include <components/misc/pathhelpers.hpp>
#include <components/misc/strings/algorithm.hpp>

#include "../mwlua/playerscripts.hpp"
#include "../mwrender/camera.hpp"
#include "client.hpp"

#include "../mwbase/environment.hpp"
#include "../mwbase/inputmanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwmechanics/actorutil.hpp"
#include "../mwmechanics/drawstate.hpp"
#include "../mwworld/class.hpp"
#include "../mwworld/esmstore.hpp"
#include "../mwworld/datetimemanager.hpp"
#include <cmath>
#include <numbers>

namespace LuaV2
{
    namespace
    {
        std::shared_ptr<const RecordCatalog> inventoryRecords(const MWWorld::ESMStore& store)
        {
            auto catalog = std::make_shared<RecordCatalog>();
            const auto add = [&](const auto& records, const RecordType& type) {
                for (const auto& record : records)
                    EsmLoader::addInventoryRecord(*catalog, record, type);
            };
            add(store.get<ESM::Apparatus>(), MorrowindRecords::Apparatus);
            add(store.get<ESM::Armor>(), MorrowindRecords::Armor);
            add(store.get<ESM::Book>(), MorrowindRecords::Book);
            add(store.get<ESM::Clothing>(), MorrowindRecords::Clothing);
            add(store.get<ESM::Ingredient>(), MorrowindRecords::Ingredient);
            add(store.get<ESM::Light>(), MorrowindRecords::Light);
            add(store.get<ESM::Lockpick>(), MorrowindRecords::Lockpick);
            add(store.get<ESM::Miscellaneous>(), MorrowindRecords::Miscellaneous);
            add(store.get<ESM::Potion>(), MorrowindRecords::Potion);
            add(store.get<ESM::Probe>(), MorrowindRecords::Probe);
            add(store.get<ESM::Repair>(), MorrowindRecords::Repair);
            add(store.get<ESM::Weapon>(), MorrowindRecords::Weapon);
            add(store.get<ESM::Creature>(), MorrowindRecords::Creature);
            add(store.get<ESM::Enchantment>(), MorrowindRecords::Enchantment);
            add(store.get<ESM::MagicEffect>(), MorrowindRecords::MagicEffect);
            add(store.get<ESM::Spell>(), MorrowindRecords::Spell);
            add(store.get<ESM::GameSetting>(), MorrowindRecords::GameSetting);
            return catalog;
        }

        void applyActions(const ControlState& state, const ControlActions& actions,
            MWBase::LuaManager::ActorControls& controls, MWLua::PlayerScripts* scripts)
        {
            const auto& env = MWBase::Environment::get();
            auto& windows = *env.getWindowManager();
            if (!scripts || !scripts->combatOverridden())
            {
                const auto player = env.getWorld()->getPlayerPtr();
                using MWMechanics::DrawState;
                if (state.mEnabled && !actions.mStance.empty())
                {
                    if (actions.mStance == "Nothing")
                        MWMechanics::changeStance(player, DrawState::Nothing);
                    else if (actions.mStance == "Weapon" && state.mFightingEnabled)
                        MWMechanics::changeStance(player, DrawState::Weapon);
                    else if (actions.mStance == "Spell" && state.mMagicEnabled)
                    {
                        if (state.mWerewolf)
                            windows.messageBox("#{sWerewolfRefusal}");
                        else
                            MWMechanics::changeStance(player, DrawState::Spell);
                    }
                }
                using MWMechanics::AttackType;
                controls.mUse = state.mEnabled && actions.mUse ? AttackType::Any : AttackType::NoAttack;
                controls.mChanged = true;
            }

            if (!state.mUiEnabled || actions.mWindow.empty() || (scripts && scripts->uiOverridden()))
                return;
            if (actions.mWindow == "Close")
                windows.popGuiMode();
            else if (actions.mWindow == "Inventory" && windows.getMode() == MWGui::GM_None)
                windows.pushGuiMode(MWGui::GM_Inventory);
            else if (actions.mWindow == "Journal" && state.mJournalEnabled)
                windows.pushGuiMode(MWGui::GM_Journal);
            else if (actions.mWindow == "QuickKeys")
            {
                if (state.mWerewolf)
                    windows.messageBox("#{sWerewolfRefusal}");
                else if (state.mCharacterReady)
                    windows.pushGuiMode(MWGui::GM_QuickKeysMenu);
            }
        }

        Network::PrivateIdentity readIdentity(ESM::ESMReader& reader)
        {
            const auto world = Network::WorldId::parse(reader.getHNString("WRLD"));
            const auto character = Network::CharacterId::parse(reader.getHNString("CHAR"));
            if (!world || !character)
                throw std::runtime_error("Invalid private world or character ID");
            return { *world, *character };
        }
    }

    PrivateWorld::PrivateWorld(Client& client, const VFS::Manager& vfs, const Files::Collections& files,
        const std::vector<std::string>& content)
        : mClient(client)
        , mVfs(vfs)
        , mFiles(files)
        , mContent(content)
    {
    }

    std::shared_ptr<const Bundle> PrivateWorld::readScripts() const
    {
        auto scripts = std::make_shared<Bundle>();
        scripts->mContentNames = mContent;
        scripts->mRecords = inventoryRecords(*MWBase::Environment::get().getESMStore());
        for (const auto& name : mContent)
        {
            if (!Misc::StringUtils::ciEndsWith(name, ".nscripts"))
                continue;

            const auto& manifest = mFiles.getCollection(Misc::getFileExtension(name)).getPath(name);
            addDeclarations(*scripts, mVfs, name, readSource(manifest));
        }
        return scripts;
    }

    void PrivateWorld::begin(ESM::ESMReader* identity)
    {
        if (mSession)
            throw std::logic_error("Duplicate private world identity");
        if (mClient.networkActive())
            throw std::runtime_error("Disconnect from multiplayer before starting a private world");

        MWBase::Environment::get().getWorld()->getCamera()->controller() = {};
        const auto ids = identity ? readIdentity(*identity) : Network::PrivateIdentity{};
        mSession.emplace(mClient.runtime(), readScripts(), ids, mAdapter.createWorld());
    }

    void PrivateWorld::worldReady()
    {
        mAdapter.update(mSession->world(), mSession->identity().mCharacter.toString());
        mSession->worldReady();
        mClient.startWorldUi(mSession->replica(), mSession->identity().mCharacter.toString(),
            [this](const ObjectState& object) { return mAdapter.resolve(object); });
        mClient.ui().mOpenContainer = [this](const std::string& id) {
            return mAdapter.openContainer(mSession->world(), id);
        };
        ++mInputSession;
    }

    void PrivateWorld::updateInput(ControlState& state, std::span<const int> presses)
    {
        if (!mSession || !mSession->admitted())
            return;

        const auto player = MWBase::Environment::get().getWorld()->getPlayerPtr();
        auto* scripts = dynamic_cast<MWLua::PlayerScripts*>(player.getRefData().getLuaScripts());
        auto& controls = scripts ? *scripts->getActorControls() : mControls;
        state.mSneaking = controls.mSneak;
        state.mPrivate = true;
        const bool overridden = scripts && scripts->movementOverridden();
        const bool alwaysRun = state.mAlwaysRun;
        const auto movement = sampleMovement(state, presses);
        if (overridden)
            state.mAlwaysRun = alwaysRun;
        if (const auto& actions = mClient.controls().actions())
            applyActions(state, *actions, controls, scripts);
        if (movement && !overridden)
        {
            if (state.mEnabled && movement->mHasFacing)
            {
                const auto& position = player.getRefData().getPosition();
                controls.mYawChange = std::remainder(movement->mYaw - position.rot[2], 2 * std::numbers::pi_v<float>);
                controls.mPitchChange = movement->mPitch - position.rot[0];
            }
            controls.mMovement = movement->mForward;
            controls.mSideMovement = movement->mRight;
            controls.mRun = movement->mRun;
            controls.mJump = movement->mJump;
            controls.mSneak = movement->mSneak;
            controls.mChanged = true;
        }
    }

    std::optional<Movement> PrivateWorld::sampleMovement(ControlState& state, std::span<const int> presses)
    {
        if (!mSession || !mSession->admitted())
            return {};

        state.mSession = mInputSession;
        state.readInput(presses);
        auto& input = *MWBase::Environment::get().getInputManager();
        auto request = mClient.controls().sample(state, presses);
        // A session controller can override one input step, subject to the same native and SERVER checks.
        if (auto scripted = mSession->takeMovementRequest())
            request = scripted;
        if (!request)
            return {};
        const Movement stopped{ .mSneak = state.mSneaking };
        if (!state.mEnabled)
            return stopped;
        request->mJump &= input.getControlSwitch("playerjumping");
        if (!mSession->allowsMovement(*request))
            return stopped;
        return request;
    }

    bool PrivateWorld::allowTimePassage(std::string_view source)
    {
        return !mSession || !mSession->admitted() || mSession->world().mTimePassage(source);
    }

    bool PrivateWorld::allowRest()
    {
        return !mSession || !mSession->admitted() || mSession->world().mRestAction("Rest");
    }

    bool PrivateWorld::uiPauseRequested() const
    {
        // A local input capture has no authority over a hosted or remote multiplayer simulation.
        return mSession && mSession->admitted() && mClient.ui().pauseRequested();
    }

    void PrivateWorld::stop()
    {
        if (mSession)
            mClient.endWorldUi();
        mActivations.clear();
        mSession.reset();
        mAdapter = {};
        mControls = {};
    }

    void PrivateWorld::writeIdentity(ESM::ESMWriter& writer) const
    {
        if (!mSession)
            throw std::logic_error("Cannot save without an active private world");
        const auto& ids = mSession->identity();
        writer.startRecord(sIdentityRecord);
        writer.writeHNString("WRLD", ids.mWorld.toString());
        writer.writeHNString("CHAR", ids.mCharacter.toString());
        writer.endRecord(sIdentityRecord);
    }

    void PrivateWorld::afterSimulation(double seconds)
    {
        if (mSession && mSession->admitted())
        {
            mAdapter.update(mSession->world(), mSession->identity().mCharacter.toString());
            mSession->afterSimulation(seconds);
        }
    }

    void PrivateWorld::preRender(double seconds)
    {
        if (mSession)
        {
            // A paused inventory must still resolve requests without advancing simulation time.
            if (MWBase::Environment::get().getWorld()->getTimeManager()->isPaused())
                mSession->processInventory();
            mSession->preRender(seconds);
        }
    }
}
