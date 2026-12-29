#ifndef COMPONENTS_MISC_COLOR
#define COMPONENTS_MISC_COLOR

#include <components/misc/vector.hpp>
#include <string>


namespace Misc
{
    class Color
    {
        explicit Color(Misc::Vec4f&& value)
            : mValue(value)
        {
        }

    public:
        Color() = default;
        Color(float r, float g, float b, float a);

        float r() const { return mValue.r(); }
        float g() const { return mValue.g(); }
        float b() const { return mValue.b(); }
        float a() const { return mValue.a(); }

        std::string toString() const;

        static Color fromHex(std::string_view hex);
        static Color fromRGB(unsigned int value);
        static Color fromVec(Misc::Vec4f value);

        std::string toHex() const;
        unsigned int toRGBA() const
        {
            unsigned packed = 0;
            for (int i = 0; i < 4; ++i)
                packed |= static_cast<unsigned>(std::clamp(mValue[i] * 255.f, 0.f, 255.f)) << (8 * i);
            return packed;
        }
        Misc::Vec4f toVec() const { return mValue; }

        friend bool operator==(const Color& l, const Color& r);

    private:
        Misc::Vec4f mValue;
    };
}

#endif // !COMPONENTS_MISC_COLOR
