#include "statemanagerimp.hpp"

#include <stdexcept>

#include <components/debug/debuglog.hpp>

#include "../mwbase/dialoguemanager.hpp"
#include "../mwbase/environment.hpp"
#include "../mwbase/inputmanager.hpp"
#include "../mwbase/luamanager.hpp"
#include "../mwbase/mechanicsmanager.hpp"
#include "../mwbase/scriptmanager.hpp"
#include "../mwbase/soundmanager.hpp"
#include "../mwbase/windowmanager.hpp"
#include "../mwbase/world.hpp"
#include "../mwrender/camera.hpp"

void MWState::StateManager::cleanup(bool force)
{
    mReturnToTitle = false;
    const bool hadWorldSession = std::exchange(mHasWorldSession, false);
    if (mReplicaScene)
    {
        mState = State_NoGame;
        if (hadWorldSession && mOnStateChanged)
            mOnStateChanged();
        return;
    }
    if (mState != State_NoGame || hadWorldSession || force)
    {
        MWBase::Environment::get().getSoundManager()->clear();
        MWBase::Environment::get().getDialogueManager()->clear();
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

MWState::StateManager::StateManager(std::function<void(bool)> startServerWorld)
    : mQuitRequest(false)
    , mState(State_NoGame)
    , mStartServerWorld(std::move(startServerWorld))
{
    if (!mStartServerWorld)
        throw std::invalid_argument("A world session starter is required");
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

void MWState::StateManager::prepareReplicaSession()
{
    if (!mReplicaScene || mHasWorldSession || mState != State_NoGame || mNewGameRequest)
        throw std::logic_error("Cannot attach a replica while changing worlds");
    mHasWorldSession = true;
}

void MWState::StateManager::prepareWorldSession(std::string_view cell, const ESM::Position& position, bool thirdPerson)
{
    if (mState != State_NoGame || mNewGameRequest)
        throw std::logic_error("Cannot attach a session while changing worlds");

    const auto& env = MWBase::Environment::get();
    auto& world = *env.getWorld();
    cleanup();
    mHasWorldSession = true;
    try
    {
        world.setupPlayer();
        world.renderPlayer();
        auto& camera = *world.getCamera();
        camera.controller() = {};
        camera.controller().mPrimary = thirdPerson ? MWRender::Camera::Mode::ThirdPerson : MWRender::Camera::Mode::FirstPerson;
        camera.setMode(camera.controller().mPrimary, true);
        world.changeToCell(ESM::RefId::deserializeText(cell), position, false);
        env.getWindowManager()->updatePlayer();
    }
    catch (...)
    {
        cleanup(true);
        throw;
    }
}

void MWState::StateManager::beginGameplay()
{
    if (!mHasWorldSession || mState != State_NoGame)
        throw std::logic_error("No prepared world to enter");

    mState = State_Running;
    if (mOnStateChanged)
        mOnStateChanged();
    if (!mReplicaScene)
        MWBase::Environment::get().getWindowManager()->fadeScreenIn(0);
}

void MWState::StateManager::newGame(bool bypass)
{
    if (mHasWorldSession)
        return;
    cleanup();
    mStartServerWorld(bypass);
}

void MWState::StateManager::endGame()
{
    if (!mHasWorldSession || mState != State_Running)
        return;
    mState = State_Ended;
    if (mOnStateChanged)
        mOnStateChanged();
}

void MWState::StateManager::resumeGame()
{
    if (!mHasWorldSession || mState != State_Ended)
        return;
    mState = State_Running;
    if (mOnStateChanged)
        mOnStateChanged();
}

void MWState::StateManager::update()
{
    if (mHasWorldSession)
        mNewGameRequest.reset();

    // Unload outside the requesting CLIENT callback. An explicit world change takes priority.
    if (std::exchange(mReturnToTitle, false) && !mNewGameRequest)
    {
        cleanup();
        return;
    }

    if (mNewGameRequest.has_value())
    {
        const auto request = std::exchange(mNewGameRequest, std::nullopt);
        newGame(request->mBypass);
    }
}
