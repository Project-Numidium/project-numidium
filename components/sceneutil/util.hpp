#ifndef NUMIDIUM_COMPONENTS_SCENEUTIL_UTIL_H
#define NUMIDIUM_COMPONENTS_SCENEUTIL_UTIL_H

#include <osg/BoundingSphere>
#include <osg/Matrixf>
#include <osg/Texture>
#include <osg/Vec4f>

namespace SceneUtil
{
    // Transform a bounding sphere by a matrix
    // based off private code in osg::Transform
    // TODO: patch osg to make public
    template <typename VT>
    inline void transformBoundingSphere(const osg::Matrixf& matrix, osg::BoundingSphereImpl<VT>& bsphere)
    {
        VT xdash = bsphere._center;
        xdash.x() += bsphere._radius;
        xdash = xdash * matrix;

        VT ydash = bsphere._center;
        ydash.y() += bsphere._radius;
        ydash = ydash * matrix;

        VT zdash = bsphere._center;
        zdash.z() += bsphere._radius;
        zdash = zdash * matrix;

        bsphere._center = bsphere._center * matrix;

        xdash -= bsphere._center;
        typename VT::value_type sqrlenXdash = xdash.length2();

        ydash -= bsphere._center;
        typename VT::value_type sqrlenYdash = ydash.length2();

        zdash -= bsphere._center;
        typename VT::value_type sqrlenZdash = zdash.length2();

        bsphere._radius = sqrlenXdash;
        if (bsphere._radius < sqrlenYdash)
            bsphere._radius = sqrlenYdash;
        if (bsphere._radius < sqrlenZdash)
            bsphere._radius = sqrlenZdash;
        bsphere._radius = sqrtf(bsphere._radius);
    }

    osg::Vec4f colourFromRGB(unsigned int clr);

    osg::Vec4f colourFromRGBA(unsigned int value);

    float makeOsgColorComponent(unsigned int value, unsigned int shift);

    // Compute the unsized format equivalent to the given pixel format
    // Unlike osg::Image::computePixelFormat, this also covers compressed formats
    GLenum computeUnsizedPixelFormat(GLenum format);

    // Recover the presumed texture type for the given texture unit
    // It may be set as a state attribute or it may come from the used texture's name
    const std::string& getTextureType(const osg::StateSet& stateset, const osg::Texture& texture, unsigned int texUnit);

}

#endif
