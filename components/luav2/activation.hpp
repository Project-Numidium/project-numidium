#ifndef NUMIDIUM_COMPONENTS_LUAV2_ACTIVATION_H
#define NUMIDIUM_COMPONENTS_LUAV2_ACTIVATION_H

#include "activationtypes.hpp"

#include <components/lua/binding.hpp>

#include <optional>
#include <string>

namespace LuaV2
{
    class Runtime;
    class WorldBindings;
    class RuntimeSignal;

    // The simulation validates reach and authority before consulting the game rules.
    struct ActivationContext
    {
        std::string mActor;
        std::string mCharacter;
        std::string mTarget;
        std::string mTargetType;
        std::string mSource;
    };

    class ActivationService
    {
    public:
        void registerServer(Runtime& runtime, WorldBindings& view);
        void registerClient(Runtime& runtime, WorldBindings& view, std::optional<std::string>& pending);
        ActivationDecision decide(const ActivationContext& request, std::string* action = nullptr) const;
        void resolved(std::string_view target, ActivationDecision decision, ActivationFailure failure = ActivationFailure::None);

    private:
        WorldBindings* mView = nullptr;
        LuaUtil::Binding::RegistryRef mDecide;
        RuntimeSignal* mResolved = nullptr;
    };
}

#endif
