#ifndef NUMIDIUM_COMPONENTS_MISC_BOUNDS_HPP
#define NUMIDIUM_COMPONENTS_MISC_BOUNDS_HPP

#include "vector.hpp"
#include <limits>

namespace Misc
{
    template <typename T>
    class Bounds
    {
    public:
        using Point = Vector<3, T>;
        Point mMin{ typename Point::Storage(std::numeric_limits<T>::max()) };
        Point mMax{ typename Point::Storage(std::numeric_limits<T>::lowest()) };
        Bounds() = default;
        Bounds(Point low, Point high)
            : mMin(low)
            , mMax(high)
        {
        }
        Bounds(T x, T y, T z, T xx, T yy, T zz)
            : mMin(x, y, z)
            , mMax(xx, yy, zz)
        {
        }
        template <class U>
        Bounds(const Bounds<U>& b)
            : mMin(b.mMin)
            , mMax(b.mMax)
        {
        }
        void init() { *this = {}; }
        void set(Point low, Point high)
        {
            mMin = low;
            mMax = high;
        }
        void set(T x, T y, T z, T xx, T yy, T zz) { set({ x, y, z }, { xx, yy, zz }); }
        T xMin() const { return mMin.x(); }
        T yMin() const { return mMin.y(); }
        T zMin() const { return mMin.z(); }
        T xMax() const { return mMax.x(); }
        T yMax() const { return mMax.y(); }
        T zMax() const { return mMax.z(); }
        T& xMin() { return mMin.x(); }
        T& yMin() { return mMin.y(); }
        T& zMin() { return mMin.z(); }
        T& xMax() { return mMax.x(); }
        T& yMax() { return mMax.y(); }
        T& zMax() { return mMax.z(); }
        bool valid() const { return glm::all(glm::lessThanEqual(mMin.mValue, mMax.mValue)); }
        void expandBy(const Point& p)
        {
            mMin.mValue = glm::min(mMin.mValue, p.mValue);
            mMax.mValue = glm::max(mMax.mValue, p.mValue);
        }
        void expandBy(T x, T y, T z) { expandBy(Point(x, y, z)); }
        void expandBy(const Bounds& b)
        {
            if (b.valid())
            {
                expandBy(b.mMin);
                expandBy(b.mMax);
            }
        }
        void expandSphere(const Point& p, T radius)
        {
            if (radius < 0)
                return;
            Point extent(radius, radius, radius);
            expandBy(p - extent);
            expandBy(p + extent);
        }
        Point center() const { return (mMin + mMax) * T(.5); }
        Point corner(unsigned i) const
        {
            return { i & 1 ? xMax() : xMin(), i & 2 ? yMax() : yMin(), i & 4 ? zMax() : zMin() };
        }
        T radius2() const { return (mMax - mMin).length2() * T(.25); }
        T radius() const { return std::sqrt(radius2()); }
        bool contains(const Point& v) const
        {
            return glm::all(glm::lessThanEqual(mMin.mValue, v.mValue))
                && glm::all(glm::lessThanEqual(v.mValue, mMax.mValue));
        }
        bool intersects(const Bounds& other) const
        {
            return glm::all(glm::lessThanEqual(mMin.mValue, other.mMax.mValue))
                && glm::all(glm::lessThanEqual(other.mMin.mValue, mMax.mValue));
        }
        bool operator==(const Bounds&) const = default;
    };
    using Boundsf = Bounds<float>;
    using Boundsd = Bounds<double>;
}
#endif
