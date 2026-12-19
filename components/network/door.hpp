#ifndef NUMIDIUM_NETWORK_DOOR_H
#define NUMIDIUM_NETWORK_DOOR_H

#include <cstdint>

namespace Network
{
    struct DoorState
    {
        std::uint32_t mId;
        std::uint32_t mRevision = 0;
        bool mOpen = false;

        bool operator==(const DoorState&) const = default;
    };

}

#endif
