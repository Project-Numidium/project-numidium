#ifndef NUMIDIUM_COMPONENTS_MISC_FINITEVALUES_HPP
#define NUMIDIUM_COMPONENTS_MISC_FINITEVALUES_HPP

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <components/lua/luastate.hpp>

#include <cmath>
#include <stdexcept>
#include <type_traits>
#include <utility>

namespace Misc
{
    template <class T>
    struct FiniteValue
    {
        T mValue;

        FiniteValue(T v)
        {
            constexpr bool isVecType
                = std::is_same_v<glm::vec2, T> || std::is_same_v<glm::vec3, T> || std::is_same_v<glm::vec4, T>;

            if constexpr (isVecType)
            {
                for (glm::length_t i = 0; i < T::length(); ++i)
                    if (!std::isfinite(v[i]))
                        throw std::invalid_argument("Vector must contain finite numbers");
            }
            else
            {
                if (!std::isfinite(v))
                    throw std::invalid_argument("Value must be a finite number");
            }
            mValue = v;
        }

        operator T() const { return mValue; }
    };

    using FiniteDouble = FiniteValue<double>;

    using FiniteFloat = FiniteValue<float>;

    using FiniteVec2f = FiniteValue<glm::vec2>;

    using FiniteVec3f = FiniteValue<glm::vec3>;

    using FiniteVec4f = FiniteValue<glm::vec4>;
}

#endif
