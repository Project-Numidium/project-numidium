#include "profile.hpp"

#include <components/physics/backend/jolt/runtime.hpp>

namespace MWPhysics
{
    bool hasProfiler() { return true; }

    std::string profile() { return Physics::Jolt::queryProfile(); }
}
