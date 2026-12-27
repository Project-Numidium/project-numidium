
#include "lightcommon.hpp"
#include <components/esm3/loadligh.hpp>
#include <components/esm4/loadligh.hpp>

namespace SceneUtil
{
    namespace
    {
        template <class Record>
        Render::Light describeLight(unsigned int rgb, float radius, unsigned int flags)
        {
            return { { (rgb & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, ((rgb >> 16) & 255) / 255.f, 1.f }, radius,
                (flags & Record::Flicker) != 0, (flags & Record::FlickerSlow) != 0, (flags & Record::Negative) != 0,
                (flags & Record::Pulse) != 0, (flags & Record::PulseSlow) != 0, (flags & Record::OffDefault) != 0 };
        }
    }

    LightCommon::LightCommon(const ESM::Light& light)
        : Render::Light(describeLight<ESM::Light>(
              light.mData.mColor, static_cast<float>(light.mData.mRadius), light.mData.mFlags))
    {
    }

    LightCommon::LightCommon(const ESM4::Light& light)
        : Render::Light(
              describeLight<ESM4::Light>(light.mData.colour, static_cast<float>(light.mData.radius), light.mData.flags))
    {
    }
}
