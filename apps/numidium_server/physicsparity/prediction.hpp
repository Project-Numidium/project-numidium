#ifndef NUMIDIUM_SERVER_PHYSICSPARITY_PREDICTION_HPP
#define NUMIDIUM_SERVER_PHYSICSPARITY_PREDICTION_HPP

#include <components/misc/vector.hpp>
#include <components/network/actorprotocol.hpp>
#include <components/network/prediction.hpp>
#include <components/network/sessionscripts.hpp>
#include <components/network/worldsession.hpp>

#include <algorithm>
#include <cmath>
#include <deque>
#include <iostream>
#include <stdexcept>

namespace PhysicsParity
{
    template <class Setup>
    Misc::Vec3f verifyPrediction(Network::WorldSession world, int fps, unsigned latency, float forward, Setup setup)
    {
        using namespace Network;
        const auto require = [](bool condition, const char* message) {
            if (!condition)
                throw std::runtime_error(message);
        };
        // Replay in an independent scene so prediction cannot move the authoritative actor.
        WorldSession replica = world;
        replica.startObjects();
        setup(replica, true);
        SessionScripts client(replica);
        world.startObjects();
        setup(world, false);
        SessionScripts server(world);
        const auto& rules = server.movement();
        world.prepareSpawn(rules);
        const auto* player = world.createCharacter(AccountId::generate(), "Predicted");
        world.addPlayer(*player);
        const auto id = player->mActor.mId;
        replica.prepareSpawn(client.movement());
        const auto* local = replica.createCharacter(AccountId::generate(), "Predicted");
        replica.addPlayer(*local);
        require(local->mActor.mId == id, "Unexpected local actor ID");
        const auto node = world.graph()->find("actor:" + std::to_string(id));
        Prediction prediction(id, node->mState.mPosition);
        MovementQueue commands;
        std::deque<std::pair<ActorState, Physics::Point>> snapshots;
        unsigned sequence = 0;
        unsigned jumps = 0;
        unsigned corrections = 0;
        float largestCorrection = 0;
        const auto send = [&](LuaV2::Movement input) {
            const MovementIntent intent{ ++sequence, input };
            commands.push(intent);
            commands.push(intent); // Duplicate delivery must not add a simulation tick.
            jumps += input.mJump;
            return sequence;
        };
        for (int frame = 0; frame < 2 * fps; ++frame)
        {
            // One jump and an axis that cannot be represented exactly on the wire.
            const LuaV2::Movement input{ .mForward = frame < fps ? forward : 0.f, .mJump = frame == 0 };
            prediction.advance(client.movement(), 1.0 / fps, input, send);
            while (auto intent = commands.take(local->mActor.mTravelSequence))
            {
                const auto accepted = world.stepPlayer(id, intent, rules, movementSeconds);
                require(accepted.has_value(), "Unacknowledged input");
                if (intent->mSequence % stepsPerSnapshot != 0)
                    continue;
                snapshots.emplace_back(*accepted, node->mState.mPosition);
                if (snapshots.size() > latency)
                {
                    const auto& [state, feet] = snapshots.front();
                    const auto predicted = prediction.position();
                    prediction.reconcile(client.movement(), state, feet);
                    const float correction = (prediction.position() - predicted).length();
                    require(std::isfinite(correction), "Non-finite prediction correction");
                    corrections += correction > 0;
                    largestCorrection = std::max(largestCorrection, correction);
                    snapshots.pop_front();
                }
            }
            const auto feet = node->mState.mPosition;
            require((prediction.position() - Misc::Vec3f(feet.mX, feet.mY, feet.mZ)).length() < 0.01f,
                "Prediction diverged after replaying a delayed snapshot");
        }
        require(sequence == 2 * physicsHz && jumps == 1 && prediction.grounded(), "Frame rate changed the tick count or jump");
        std::cout << "Prediction at " << fps << " FPS, " << latency << " snapshots delayed: " << corrections
                  << " corrections in " << sequence << " ticks, largest " << largestCorrection << " units\n";
        // Both sessions process identical, wire-quantized commands in independent scenes.
        require(corrections == 0, "Reconciliation concealed a prediction divergence");
        if (forward > 0)
            require(prediction.position().y() > 100.f, "Horizontal momentum was lost during the jump");
        return prediction.position();
    }
}
#endif
