#ifndef NUMIDIUM_COMPONENTS_MISC_VECTOR_HPP
#define NUMIDIUM_COMPONENTS_MISC_VECTOR_HPP

#include <glm/geometric.hpp>
#include <glm/vec2.hpp>
#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <ostream>
#include <type_traits>

namespace Misc
{
    // Coordinates are also used as packed values by NIF and network readers.
    // Products of two coordinates are dot products. Use componentMultiply for per-axis scaling.
    template <int N, class T>
    struct Vector
    {
        using value_type = T;
        using Storage = glm::vec<N, T, glm::packed_highp>;
        static constexpr int num_components = N;
        Storage mValue{ T(0) };
        constexpr Vector() = default;
        constexpr explicit Vector(const Storage& v)
            : mValue(v)
        {
        }
        constexpr Vector(T x, T y) requires(N == 2)
            : mValue(x, y)
        {
        }
        constexpr Vector(T x, T y, T z) requires(N == 3)
            : mValue(x, y, z)
        {
        }
        constexpr Vector(T x, T y, T z, T w) requires(N == 4)
            : mValue(x, y, z, w)
        {
        }
        constexpr Vector(const Vector<N - 1, T>& v, T last) requires(N >= 3)
            : mValue(v.mValue, last)
        {
        }
        template <class U>
        constexpr Vector(const Vector<N, U>& v)
            : mValue(v.mValue)
        {
        }

        // Interchange with packed coordinate types used by external tools.
        template <class V>
        requires requires(const V& v)
        {
            requires V::num_components == N;
            requires std::is_same_v<typename V::value_type, T>;
            requires(!requires { typename V::Storage; });
            v.ptr();
        }
        Vector(const V& v)
        {
            for (int i = 0; i < N; ++i)
                mValue[i] = v[i];
        }

        template <class V>
        requires requires(V& v)
        {
            requires V::num_components == N;
            requires std::is_same_v<typename V::value_type, T>;
            requires(!requires { typename V::Storage; });
            v.ptr();
        }
        operator V() const
        {
            V result;
            for (int i = 0; i < N; ++i)
                result[i] = mValue[i];
            return result;
        }

        constexpr T& operator[](int i) { return mValue[i]; }
        constexpr T operator[](int i) const { return mValue[i]; }
        constexpr T* ptr() { return &mValue[0]; }
        constexpr const T* ptr() const { return &mValue[0]; }
        constexpr T& x() { return mValue.x; }
        constexpr T x() const { return mValue.x; }
        constexpr T& y() { return mValue.y; }
        constexpr T y() const { return mValue.y; }
        constexpr T& z() requires(N >= 3) { return mValue.z; }
        constexpr T z() const requires(N >= 3) { return mValue.z; }
        constexpr T& w() requires(N == 4) { return mValue.w; }
        constexpr T w() const requires(N == 4) { return mValue.w; }
        constexpr T& r() { return mValue.r; }
        constexpr T r() const { return mValue.r; }
        constexpr T& g() { return mValue.g; }
        constexpr T g() const { return mValue.g; }
        constexpr T& b() requires(N >= 3) { return mValue.b; }
        constexpr T b() const requires(N >= 3) { return mValue.b; }
        constexpr T& a() requires(N == 4) { return mValue.a; }
        constexpr T a() const requires(N == 4) { return mValue.a; }

        template <typename... U>
        constexpr void set(U... values)
        {
            mValue = Storage(values...);
        }
        constexpr bool operator==(const Vector&) const = default;
        constexpr bool operator<(const Vector& rhs) const
        {
            for (int i = 0; i < N; ++i)
                if (mValue[i] != rhs[i])
                    return mValue[i] < rhs[i];
            return false;
        }
        constexpr Vector operator-() const { return Vector(-mValue); }
        constexpr Vector operator+(const Vector& rhs) const { return Vector(mValue + rhs.mValue); }
        constexpr Vector operator-(const Vector& rhs) const { return Vector(mValue - rhs.mValue); }
        constexpr Vector operator*(T scalar) const { return Vector(mValue * scalar); }
        constexpr Vector operator/(T scalar) const { return Vector(mValue / scalar); }
        constexpr Vector& operator+=(const Vector& rhs)
        {
            mValue += rhs.mValue;
            return *this;
        }
        constexpr Vector& operator-=(const Vector& rhs)
        {
            mValue -= rhs.mValue;
            return *this;
        }
        constexpr Vector& operator*=(T scalar)
        {
            mValue *= scalar;
            return *this;
        }
        constexpr Vector& operator/=(T scalar)
        {
            mValue /= scalar;
            return *this;
        }
        T operator*(const Vector& rhs) const { return glm::dot(mValue, rhs.mValue); }
        Vector operator^(const Vector& rhs) const requires(N == 3) { return Vector(glm::cross(mValue, rhs.mValue)); }
        T length2() const { return *this * *this; }
        T length() const { return glm::length(mValue); }
        T normalize()
        {
            const auto magnitude = length();
            if (magnitude > 0)
                mValue *= T(1) / magnitude;
            return magnitude;
        }
        bool isNaN() const { return glm::any(glm::isnan(mValue)); }
        bool valid() const { return !isNaN(); }

        friend std::ostream& operator<<(std::ostream& out, const Vector& v)
        {
            out << v.x();
            for (int i = 1; i < N; ++i)
                out << ' ' << v[i];
            return out;
        }
    };

    template <int N, typename T>
    constexpr Vector<N, T> componentMultiply(const Vector<N, T>& a, const Vector<N, T>& b)
    {
        return Vector<N, T>(a.mValue * b.mValue);
    }

    using Vec2f = Vector<2, float>;
    using Vec3f = Vector<3, float>;
    using Vec4f = Vector<4, float>;
    using Vec2d = Vector<2, double>;
    using Vec3d = Vector<3, double>;
    using Vec2i = Vector<2, int>;
    using Vec4i = Vector<4, int>;
    using Vec4ub = Vector<4, std::uint8_t>;
    static_assert(sizeof(Vec3f) == sizeof(float) * 3 && std::is_trivially_copyable_v<Vec3f>);
    static_assert(sizeof(Vec4ub) == 4);
    inline constexpr Vec3f X_AXIS{ 1, 0, 0 }, Y_AXIS{ 0, 1, 0 }, Z_AXIS{ 0, 0, 1 };
    template <class T>
    constexpr T square(T x)
    {
        return x * x;
    }
}
#endif
