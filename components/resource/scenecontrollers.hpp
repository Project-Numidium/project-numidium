#ifndef NUMIDIUM_COMPONENTS_RESOURCE_SCENECONTROLLERS_HPP
#define NUMIDIUM_COMPONENTS_RESOURCE_SCENECONTROLLERS_HPP

#include "scenemodel.hpp"

namespace Nif
{
    struct NiObjectNET;
}
namespace Resource
{
    // The source records are borrowed during import only.
    bool addControllers(SceneModel& model, size_t index, const Nif::NiObjectNET& object, bool autoplay,
        ImageManager& images, bool unlit = false, bool mapped = false);
}
#endif
