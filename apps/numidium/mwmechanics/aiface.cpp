#include "aiface.hpp"
#include <components/misc/vector.hpp>
#include <glm/trigonometric.hpp>

#include "../mwworld/ptr.hpp"

#include "steering.hpp"

MWMechanics::AiFace::AiFace(float targetX, float targetY)
    : mTargetX(targetX)
    , mTargetY(targetY)
{
}

bool MWMechanics::AiFace::execute(const MWWorld::Ptr& actor, MWMechanics::CharacterController& /*characterController*/,
    MWMechanics::AiState& /*state*/, float /*duration*/)
{
    Misc::Vec3f dir = Misc::Vec3f(mTargetX, mTargetY, 0) - actor.getRefData().getPosition().asVec3();
    return zTurn(actor, std::atan2(dir.x(), dir.y()), glm::radians(3.f));
}
