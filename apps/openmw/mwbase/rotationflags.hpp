#ifndef GAME_MWBASE_ROTATIONFLAGS_H
#define GAME_MWBASE_ROTATIONFLAGS_H

namespace MWBase
{
    using RotationFlags = unsigned short;

    enum RotationFlag : RotationFlags
    {
        RotationFlag_none = 0,
        RotationFlag_adjust = 1,
        RotationFlag_inverseOrder = 1 << 1,
        // Server-driven motion needs collision immediately and uses server navigation.
        RotationFlag_replicated = 1 << 2,
    };
}

#endif
