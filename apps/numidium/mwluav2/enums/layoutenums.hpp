#ifndef NUMIDIUM_MWLUAV2_ENUMS_LAYOUTENUMS_HPP
#define NUMIDIUM_MWLUAV2_ENUMS_LAYOUTENUMS_HPP

namespace LuaV2
{
    enum class Alignment
    {
        Start,
        Center,
        End,
        Stretch
    };

    enum class Justification
    {
        Start,
        Center,
        End,
        SpaceBetween,
        SpaceAround,
        SpaceEvenly
    };

    enum class FlexDirection
    {
        Row,
        Column
    };

    enum class DominantAxis
    {
        X,
        Y
    };

    enum class TrackKind
    {
        Auto,
        Pixels,
        Fraction
    };
}

#endif
