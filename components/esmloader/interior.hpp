#ifndef NUMIDIUM_ESMLOADER_INTERIOR_HPP
#define NUMIDIUM_ESMLOADER_INTERIOR_HPP

#include <components/esm/position.hpp>
#include <components/render/scene.hpp>
#include <string>

namespace LuaV2
{
    class RecordCatalog;
}

namespace EsmLoader
{
    struct CellContent;

    struct Interior
    {
        struct Source
        {
            std::uint32_t mId;
            ESM::Position mPosition;
            Render::Light mLight;
            std::string mModel;
            std::string mRecordId;
            float mScale = 1;
            float mFade = 1;
            float mFalloff = 1;
            float mConeDegrees = 0;
            bool mCastShadows = false;
        };

        Render::Color mAmbient;
        Render::Color mDirectional;
        Render::Color mFog;
        float mFogNear;
        float mFogFar;
        float mAzimuth;
        float mElevation;
        std::vector<Source> mLights;
        float mFogClipDistance = 0;
        float mDirectionalFade = 1;
    };

    Interior describeInterior(const CellContent& cell, const LuaV2::RecordCatalog& records);
}

#endif
