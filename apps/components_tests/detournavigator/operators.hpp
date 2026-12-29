#ifndef NUMIDIUM_TEST_SUITE_DETOURNAVIGATOR_OPERATORS_H
#define NUMIDIUM_TEST_SUITE_DETOURNAVIGATOR_OPERATORS_H

#include <components/detournavigator/debug.hpp>
#include <components/misc/vector.hpp>

#include <deque>
#include <iomanip>
#include <limits>

#include <gtest/gtest.h>

namespace
{
    template <class T>
    struct Wrapper
    {
        const T& mValue;
    };

    template <class Range>
    inline testing::Message& writeRange(testing::Message& message, const Range& range, std::size_t newLine)
    {
        message << "{";
        std::size_t i = 0;
        for (const auto& v : range)
        {
            if (i++ % newLine == 0)
                message << "\n";
            message << Wrapper<typename std::decay<decltype(v)>::type>{ v } << ", ";
        }
        return message << "\n}";
    }
}

namespace testing
{
    template <>
    inline testing::Message& Message::operator<<(const Misc::Vec3f& value)
    {
        return (*this) << std::setprecision(std::numeric_limits<float>::max_exponent10) << "Vec3fEq(" << value.x()
                       << ", " << value.y() << ", " << value.z() << ')';
    }

    template <>
    inline testing::Message& Message::operator<<(const Misc::Vec2i& value)
    {
        return (*this) << "{" << value.x() << ", " << value.y() << '}';
    }

    template <>
    inline testing::Message& Message::operator<<(const Wrapper<Misc::Vec3f>& value)
    {
        return (*this) << value.mValue;
    }

    template <>
    inline testing::Message& Message::operator<<(const Wrapper<Misc::Vec2i>& value)
    {
        return (*this) << value.mValue;
    }

    template <>
    inline testing::Message& Message::operator<<(const Wrapper<float>& value)
    {
        return (*this) << std::setprecision(std::numeric_limits<float>::max_exponent10) << value.mValue;
    }

    template <>
    inline testing::Message& Message::operator<<(const Wrapper<int>& value)
    {
        return (*this) << value.mValue;
    }

    template <>
    inline testing::Message& Message::operator<<(const std::deque<Misc::Vec3f>& value)
    {
        return writeRange(*this, value, 1);
    }

    template <>
    inline testing::Message& Message::operator<<(const std::vector<Misc::Vec3f>& value)
    {
        return writeRange(*this, value, 1);
    }

    template <>
    inline testing::Message& Message::operator<<(const std::vector<Misc::Vec2i>& value)
    {
        return writeRange(*this, value, 1);
    }

    template <>
    inline testing::Message& Message::operator<<(const std::vector<float>& value)
    {
        return writeRange(*this, value, 3);
    }

    template <>
    inline testing::Message& Message::operator<<(const std::vector<int>& value)
    {
        return writeRange(*this, value, 3);
    }
}

#endif
