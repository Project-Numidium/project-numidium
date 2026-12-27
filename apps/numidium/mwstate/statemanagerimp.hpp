#ifndef GAME_STATE_STATEMANAGER_H
#define GAME_STATE_STATEMANAGER_H

#include <functional>
#include <optional>
#include <string_view>
#include <utility>

#include "../mwbase/statemanager.hpp"

namespace ESM { struct Position; }

namespace MWState
{
    class StateManager : public MWBase::StateManager
    {
    private:
        struct NewGameRequest
        {
            bool mBypass;
        };

        bool mQuitRequest;
        bool mReturnToTitle = false;
        std::optional<NewGameRequest> mNewGameRequest;
        State mState;
        bool mHasWorldSession = false;
        bool mReplicaScene = false;
        std::function<void()> mOnStateChanged;
        std::function<void()> mOnPlayerDeathFinished;
        const std::function<void(bool)> mStartServerWorld;

        void cleanup(bool force = false);

    public:
        explicit StateManager(std::function<void(bool)> startServerWorld);

        void useReplicaScene() { mReplicaScene = true; }
        void prepareReplicaSession();
        void beginGameplay();
        void prepareWorldSession(std::string_view cell, const ESM::Position& position, bool thirdPerson);
        bool hasWorldSession() const { return mHasWorldSession; }

        void setStateChangedCallback(std::function<void()> callback) { mOnStateChanged = std::move(callback); }

        void requestQuit() override;

        bool hasQuitRequest() const override;

        void setDeathFinishedCallback(std::function<void()> callback) { mOnPlayerDeathFinished = std::move(callback); }
        void playerDeathAnimationFinished() override;

        void requestReturnToTitle() override { mReturnToTitle = mHasWorldSession || mState != State_NoGame; }

        void requestNewGame(bool bypass) override { mNewGameRequest = NewGameRequest{ .mBypass = bypass }; }

        State getState() const override;

        void newGame(bool bypass = false) override;
        ///< Start a new game.
        ///
        /// \param bypass Skip new game mechanics.

        void endGame() override;

        void resumeGame() override;

        void update();
    };
}

#endif
