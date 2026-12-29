#include <components/misc/mathutil.hpp>
#include <numbers>

#include <gmock/gmock.h>
#include <gtest/gtest.h>

#include <cmath>
#include <iomanip>
#include <limits>
#include <utility>

MATCHER_P2(Vec3fEq, other, precision, "")
{
    return std::abs(arg.x() - other.x()) < precision && std::abs(arg.y() - other.y()) < precision
        && std::abs(arg.z() - other.z()) < precision;
}

namespace testing
{
    template <>
    inline testing::Message& Message::operator<<(const Misc::Vec3f& value)
    {
        return (*this) << std::setprecision(std::numeric_limits<float>::max_exponent10) << "Misc::Vec3f(" << value.x()
                       << ", " << value.y() << ", " << value.z() << ')';
    }

    template <>
    inline testing::Message& Message::operator<<(const Misc::Rotation& value)
    {
        return (*this) << std::setprecision(std::numeric_limits<float>::max_exponent10) << "Misc::Rotation("
                       << value.x() << ", " << value.y() << ", " << value.z() << ", " << value.w() << ')';
    }
}

namespace Misc
{
    namespace
    {
        using namespace testing;

        glm::dvec3 rotate(const Misc::Rotation& q, const glm::dvec3& v)
        {
            return glm::dquat(q.w(), q.x(), q.y(), q.z()) * v;
        }

        void expectNear(const glm::dvec3& actual, const glm::dvec3& expected, double precision)
        {
            EXPECT_NEAR(actual.x, expected.x, precision);
            EXPECT_NEAR(actual.y, expected.y, precision);
            EXPECT_NEAR(actual.z, expected.z, precision);
        }

        // Direction the angles returned by toEulerAnglesXZ point the local +Y axis at.
        glm::dvec3 forwardFromXZ(const Misc::Vec3f& angles)
        {
            const double x = angles.x();
            const double z = angles.z();
            return glm::dvec3(std::sin(z) * std::cos(x), std::cos(z) * std::cos(x), -std::sin(x));
        }

        // Inverse of the decomposition in toEulerAnglesZYX: it rotates by X then Y to bring up to +Z
        // and forward into the XY plane at heading z.
        std::pair<glm::dvec3, glm::dvec3> forwardAndUpFromZYX(const Misc::Vec3f& angles)
        {
            const glm::dquat xy = glm::angleAxis(static_cast<double>(angles.y()), glm::dvec3(0, 1, 0))
                * glm::angleAxis(static_cast<double>(angles.x()), glm::dvec3(1, 0, 0));
            const glm::dquat inverse = glm::inverse(xy);
            const double z = angles.z();
            return { inverse * glm::dvec3(std::sin(z), std::cos(z), 0), inverse * glm::dvec3(0, 0, 1) };
        }

        struct MiscToEulerAnglesXZQuatTest : TestWithParam<std::pair<Misc::Rotation, Misc::Vec3f>>
        {
        };

        TEST_P(MiscToEulerAnglesXZQuatTest, shouldReturnValueCloseTo)
        {
            const Misc::Vec3f result = toEulerAnglesXZ(GetParam().first);
            EXPECT_THAT(result, Vec3fEq(GetParam().second, 1e-6))
                << "toEulerAnglesXZ(" << GetParam().first << ") = " << result;
        }

        // The decomposition must describe the input rotation, also where the angles themselves are
        // ill-conditioned.
        TEST_P(MiscToEulerAnglesXZQuatTest, shouldReproduceForwardDirection)
        {
            const Misc::Rotation& quat = GetParam().first;
            const glm::dvec3 forward = glm::normalize(rotate(quat, glm::dvec3(0, 1, 0)));
            expectNear(forwardFromXZ(toEulerAnglesXZ(quat)), forward, 1e-6);
        }

        const std::pair<Misc::Rotation, Misc::Vec3f> eulerAnglesXZQuat[] = {
            {
                Misc::Rotation(1, 0, 0, 0),
                Misc::Vec3f(0, 0, std::numbers::pi_v<float>),
            },
            {
                Misc::Rotation(0, 1, 0, 0),
                Misc::Vec3f(0, 0, 0),
            },
            {
                Misc::Rotation(0, 0, 1, 0),
                Misc::Vec3f(0, 0, std::numbers::pi_v<float>),
            },
            {
                Misc::Rotation(0, 0, 0, 1),
                Misc::Vec3f(0, 0, 0),
            },
            {
                Misc::Rotation(-0.5, -0.5, -0.5, -0.5),
                Misc::Vec3f(-(std::numbers::pi_v<float> / 2), 0, 0),
            },
            {
                Misc::Rotation(0.5, -0.5, -0.5, -0.5),
                Misc::Vec3f(0, 0, -(std::numbers::pi_v<float> / 2)),
            },
            {
                Misc::Rotation(0.5, 0.5, -0.5, -0.5),
                Misc::Vec3f((std::numbers::pi_v<float> / 2), 0, 0),
            },
            {
                Misc::Rotation(0.5, 0.5, 0.5, -0.5),
                Misc::Vec3f(0, 0, (std::numbers::pi_v<float> / 2)),
            },
            {
                Misc::Rotation(0.5, 0.5, 0.5, 0.5),
                Misc::Vec3f(-(std::numbers::pi_v<float> / 2), 0, 0),
            },
            {
                // normalized Misc::Rotation(0.1, 0.2, 0.3, 0.4)
                Misc::Rotation(0.18257418583505536, 0.36514837167011072, 0.54772255750516607, 0.73029674334022143),
                Misc::Vec3f(-0.72972762584686279296875f, 0, -1.10714876651763916015625f),
            },
            {
                Misc::Rotation(-0.18257418583505536, 0.36514837167011072, 0.54772255750516607, 0.73029674334022143),
                Misc::Vec3f(-0.13373161852359771728515625f, 0, -1.2277724742889404296875f),
            },
            {
                Misc::Rotation(0.18257418583505536, -0.36514837167011072, 0.54772255750516607, 0.73029674334022143),
                Misc::Vec3f(0.13373161852359771728515625f, 0, -1.2277724742889404296875f),
            },
            {
                Misc::Rotation(0.18257418583505536, 0.36514837167011072, -0.54772255750516607, 0.73029674334022143),
                Misc::Vec3f(0.13373161852359771728515625f, 0, 1.2277724742889404296875f),
            },
            {
                Misc::Rotation(0.18257418583505536, 0.36514837167011072, 0.54772255750516607, -0.73029674334022143),
                Misc::Vec3f(-0.13373161852359771728515625, 0, 1.2277724742889404296875f),
            },
            // Close to pitch = -pi/2, where yaw is derived from near-zero components of the forward vector.
            // Expected values are the float64 evaluation of the input as given.
            {
                Misc::Rotation(0.246736, -0.662657, -0.662667, 0.246739),
                Misc::Vec3f(-1.5707809925079345703125f, 0, 2.5189907550811767578125f),
            },
        };

        INSTANTIATE_TEST_SUITE_P(FromQuat, MiscToEulerAnglesXZQuatTest, ValuesIn(eulerAnglesXZQuat));

        struct MiscToEulerAnglesZYXQuatTest : TestWithParam<std::pair<Misc::Rotation, Misc::Vec3f>>
        {
        };

        TEST_P(MiscToEulerAnglesZYXQuatTest, shouldReturnValueCloseTo)
        {
            const Misc::Vec3f result = toEulerAnglesZYX(GetParam().first);
            EXPECT_THAT(result, Vec3fEq(GetParam().second, 1e-6f))
                << "toEulerAnglesZYX(" << GetParam().first << ") = " << result;
        }

        TEST_P(MiscToEulerAnglesZYXQuatTest, shouldReproduceForwardAndUpDirections)
        {
            const Misc::Rotation& quat = GetParam().first;
            const glm::dvec3 forward = glm::normalize(rotate(quat, glm::dvec3(0, 1, 0)));
            const glm::dvec3 up = glm::normalize(rotate(quat, glm::dvec3(0, 0, 1)));
            const auto [actualForward, actualUp] = forwardAndUpFromZYX(toEulerAnglesZYX(quat));
            expectNear(actualForward, forward, 1e-6);
            expectNear(actualUp, up, 1e-6);
        }

        const std::pair<Misc::Rotation, Misc::Vec3f> eulerAnglesZYXQuat[] = {
            {
                Misc::Rotation(1, 0, 0, 0),
                Misc::Vec3f(std::numbers::pi_v<float>, 0, 0),
            },
            {
                Misc::Rotation(0, 1, 0, 0),
                Misc::Vec3f(std::numbers::pi_v<float>, 0, std::numbers::pi_v<float>),
            },
            {
                Misc::Rotation(0, 0, 1, 0),
                Misc::Vec3f(0, 0, std::numbers::pi_v<float>),
            },
            {
                Misc::Rotation(0, 0, 0, 1),
                Misc::Vec3f(0, 0, 0),
            },
            {
                Misc::Rotation(-0.5, -0.5, -0.5, -0.5),
                Misc::Vec3f(0, -(std::numbers::pi_v<float> / 2), -(std::numbers::pi_v<float> / 2)),
            },
            {
                Misc::Rotation(0.5, -0.5, -0.5, -0.5),
                Misc::Vec3f((std::numbers::pi_v<float> / 2), 0, -(std::numbers::pi_v<float> / 2)),
            },
            {
                Misc::Rotation(0.5, 0.5, -0.5, -0.5),
                Misc::Vec3f(0, (std::numbers::pi_v<float> / 2), -(std::numbers::pi_v<float> / 2)),
            },
            {
                Misc::Rotation(0.5, 0.5, 0.5, -0.5),
                Misc::Vec3f((std::numbers::pi_v<float> / 2), 0, (std::numbers::pi_v<float> / 2)),
            },
            {
                Misc::Rotation(0.5, 0.5, 0.5, 0.5),
                Misc::Vec3f(0, -(std::numbers::pi_v<float> / 2), -(std::numbers::pi_v<float> / 2)),
            },
            {
                // normalized Misc::Rotation(0.1, 0.2, 0.3, 0.4)
                Misc::Rotation(0.18257418583505536, 0.36514837167011072, 0.54772255750516607, 0.73029674334022143),
                Misc::Vec3f(0.1973955929279327392578125f, -0.8232119083404541015625f, -1.37340080738067626953125f),
            },
            {
                Misc::Rotation(-0.18257418583505536, 0.36514837167011072, 0.54772255750516607, 0.73029674334022143),
                Misc::Vec3f(0.78539812564849853515625f, -0.339836895465850830078125f, -1.428899288177490234375f),
            },
            {
                Misc::Rotation(0.18257418583505536, -0.36514837167011072, 0.54772255750516607, 0.73029674334022143),
                Misc::Vec3f(-0.78539812564849853515625f, 0.339836895465850830078125f, -1.428899288177490234375f),
            },
            {
                Misc::Rotation(0.18257418583505536, 0.36514837167011072, -0.54772255750516607, 0.73029674334022143),
                Misc::Vec3f(-0.78539812564849853515625f, -0.339836895465850830078125f, 1.428899288177490234375f),
            },
            {
                Misc::Rotation(0.18257418583505536, 0.36514837167011072, 0.54772255750516607, -0.73029674334022143),
                Misc::Vec3f(0.78539812564849853515625f, 0.339836895465850830078125f, 1.428899288177490234375f),
            },
            // Close to y = -pi/2, where x and z are derived from near-zero components of the up vector.
            // Expected values are the float64 evaluation of the input as given.
            {
                Misc::Rotation(0.246736, -0.662657, 0.246739, -0.662667),
                Misc::Vec3f(0.067926056683063507080078125f, -1.57078218460083007812500f, 0.644952654838562011718750f),
            },
        };

        INSTANTIATE_TEST_SUITE_P(FromQuat, MiscToEulerAnglesZYXQuatTest, ValuesIn(eulerAnglesZYXQuat));
    }
}
