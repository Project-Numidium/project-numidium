#include "statemanagerimp.hpp"

#include <sstream>
#include <stdexcept>

#include <components/debug/debuglog.hpp>

#include "../mwbase/dialoguemanager.hpp"
#include "../mwbase/environment.hpp"
#include "../mwbase/inputmanager.hpp"
#include "../mwbase/journal.hpp"
#include "../mwbase/luamanager.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/scriptmanager.hpp"
#include "../mwbase/soundmanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwluav2/privateworld.hpp"
#include "../mwrender/camera.hpp"

#include "../mwscript/globalscripts.hpp"

void MWState::StateManager::cleanup(bool force)
{
    mReturnToTitle = false;
    mPrivateWorld.stop();
    const bool hadNetworkWorld = std::exchange(mNetworkWorld, false);
    if (mState != State_NoGame || hadNetworkWorld || force)
    {
        MWBase::Environment::get().getSoundManager()->clear();
        MWBase::Environment::get().getDialogueManager()->clear();
        MWBase::Environment::get().getJournal()->clear();
        MWBase::Environment::get().getScriptManager()->clear();
        MWBase::Environment::get().getWindowManager()->clear();
        MWBase::Environment::get().getWorld()->clear();
        MWBase::Environment::get().getInputManager()->clear();
        MWBase::Environment::get().getMechanicsManager()->clear();

        mState = State_NoGame;
        MWBase::Environment::get().getLuaManager()->noGame();
        if (mOnStateChanged)
            mOnStateChanged();
    }
    else
    {
        // TODO: do we need this cleanup?
        MWBase::Environment::get().getLuaManager()->clear();
    }
}

MWState::StateManager::StateManager(LuaV2::PrivateWorld& privateWorld)
    : mQuitRequest(false)
    , mState(State_NoGame)
    , mPrivateWorld(privateWorld)
{
}

void MWState::StateManager::requestQuit()
{
    mQuitRequest = true;
}

bool MWState::StateManager::hasQuitRequest() const
{
    return mQuitRequest;
}

void MWState::StateManager::playerDeathAnimationFinished()
{
    if (mOnPlayerDeathFinished)
        mOnPlayerDeathFinished();
}

MWState::StateManager::State MWState::StateManager::getState() const
{
    return mState;
}

void MWState::StateManager::prepareNetworkWorld(std::string_view cell, const ESM::Position& position)
{
    if (mState != State_NoGame || mNewGameRequest)
        throw std::logic_error("Cannot attach multiplayer while changing worlds");

    const auto& env = MWBase::Environment::get();
    auto& world = *env.getWorld();
    cleanup();
    mNetworkWorld = true;
    try
    {
        world.setupPlayer();
        world.renderPlayer();
        world.getCamera()->reset();
        world.getCamera()->controller() = {};
        world.changeToCell(ESM::RefId::deserializeText(cell), position, false);
        env.getWindowManager()->updatePlayer();
    }
    catch (...)
    {
        cleanup(true);
        throw;
    }
}

void MWState::StateManager::beginNetworkGameplay()
{
    if (!mNetworkWorld || mState != State_NoGame)
        throw std::logic_error("No prepared world to enter");

    mState = State_Running;
    if (mOnStateChanged)
        mOnStateChanged();
    MWBase::Environment::get().getWindowManager()->fadeScreenIn(0);
}

void MWState::StateManager::newGame(bool bypass)
{
    if (mNetworkWorld)
        return;
    cleanup();
    if (mStartServerWorld && mStartServerWorld(bypass))
        return;

    if (!bypass)
        MWBase::Environment::get().getWindowManager()->setNewGame(true);

    try
    {
        Log(Debug::Info) << "Starting a new game";
        mPrivateWorld.begin();
        MWBase::Environment::get().getScriptManager()->getGlobalScripts().addStartup();
        MWBase::Environment::get().getWorld()->startNewGame(bypass);

        mState = State_Running;
        mPrivateWorld.worldReady();
        MWBase::Environment::get().getLuaManager()->gameLoaded();
        if (mOnStateChanged)
            mOnStateChanged();

        MWBase::Environment::get().getWindowManager()->fadeScreenOut(0);
        MWBase::Environment::get().getWindowManager()->fadeScreenIn(1);
    }
    catch (std::exception& e)
    {
        std::stringstream error;
        error << "Failed to start new game: " << e.what();

        Log(Debug::Error) << error.str();
        cleanup(true);

        std::vector<std::string> buttons;
        buttons.emplace_back("#{Interface:OK}");
        MWBase::Environment::get().getWindowManager()->interactiveMessageBox(error.str(), buttons);
    }
}

void MWState::StateManager::endGame()
{
    mState = State_Ended;
    MWBase::Environment::get().getLuaManager()->gameEnded();
    if (mOnStateChanged)
        mOnStateChanged();
}

void MWState::StateManager::resumeGame()
{
    mState = State_Running;
    MWBase::Environment::get().getLuaManager()->gameLoaded();
    if (mOnStateChanged)
        mOnStateChanged();
}

void MWState::StateManager::update()
{
    if (mNetworkWorld)
        mNewGameRequest.reset();

    // Unload outside the requesting CLIENT callback. An explicit world change takes priority.
    if (std::exchange(mReturnToTitle, false) && !mNewGameRequest)
    {
        cleanup();
        return;
    }

    if (mNewGameRequest.has_value())
    {
        newGame(mNewGameRequest->mBypass);
        mNewGameRequest = std::nullopt;
    }
}
