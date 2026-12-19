#ifndef NUMIDIUM_MWLUAV2_ACTIVATION_HPP
#define NUMIDIUM_MWLUAV2_ACTIVATION_HPP

#include "../mwbase/luamanager.hpp"

namespace LuaV2
{
    using ActivationSource = MWBase::LuaManager::ActivationSource;

    struct PendingActivation
    {
        ESM::RefNum mTarget;
        ESM::RefNum mActor;
        ActivationSource mSource;

        bool operator==(const PendingActivation&) const = default;
    };
}

#endif
