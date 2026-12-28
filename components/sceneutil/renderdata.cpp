#include "renderdata.hpp"

#include "depth.hpp"
#include "material.hpp"
#include "textureimage.hpp"

#include <components/debug/debuglog.hpp>

#include <osg/Geometry>
#include <osg/Image>

#include <cstring>
#include <stdexcept>
#include <type_traits>

namespace SceneUtil
{
    namespace
    {
        template <class Array, std::size_t N>
        osg::ref_ptr<Array> copyArray(Render::FloatStream<N> stream)
        {
            using Value = typename Array::value_type;
            static_assert(std::is_trivially_copyable_v<Value> && sizeof(Value) == N * sizeof(float));
            osg::ref_ptr<Array> result = new Array(static_cast<unsigned int>(stream.size()));
            if (!result->empty())
                std::memcpy(&result->front(), stream.mBytes.data(), result->size() * sizeof(Value));
            return result;
        }

        GLenum primitiveMode(Render::Topology topology)
        {
            switch (topology)
            {
                case Render::Topology::Triangles:
                    return osg::PrimitiveSet::TRIANGLES;
                case Render::Topology::TriangleStrip:
                    return osg::PrimitiveSet::TRIANGLE_STRIP;
                case Render::Topology::Lines:
                    return osg::PrimitiveSet::LINES;
            }
            throw std::logic_error("Unknown mesh topology");
        }
    }

    void applyMesh(osg::Geometry& target, const Render::MeshView& mesh, std::span<const unsigned int> uvSets)
    {
        for (const auto& [topology, indices] : mesh.mPrimitives)
            target.addPrimitiveSet(new osg::DrawElementsUShort(
                primitiveMode(topology), static_cast<unsigned int>(indices.size()), indices.data()));

        target.setVertexArray(copyArray<osg::Vec3Array>(mesh.mPositions));
        if (mesh.mNormals.size())
            target.setNormalArray(copyArray<osg::Vec3Array>(mesh.mNormals), osg::Array::BIND_PER_VERTEX);
        if (mesh.mColors.size())
            target.setColorArray(copyArray<osg::Vec4Array>(mesh.mColors), osg::Array::BIND_PER_VERTEX);

        if (mesh.mTexCoords.empty())
            return;
        for (unsigned int stage = 0; stage < uvSets.size(); ++stage)
        {
            const unsigned int set = uvSets[stage] < mesh.mTexCoords.size() ? uvSets[stage] : 0;
            target.setTexCoordArray(
                stage, copyArray<osg::Vec2Array>(mesh.mTexCoords[set]), osg::Array::BIND_PER_VERTEX);
        }
    }

    osg::Vec4f toOsg(const Render::Color& color)
    {
        return { color[0], color[1], color[2], color[3] };
    }

    void applyMaterial(Material& target, const Render::Material& material)
    {
        target.setDiffuse(toOsg(material.mDiffuse));
        target.setAmbient(toOsg(material.mAmbient));
        target.setEmission(toOsg(material.mEmissive));
        target.setEmissiveMultiplier(material.mEmissiveMultiplier);
        target.setSpecular(toOsg(material.mSpecular));
        target.setShininess(material.mShininess);
    }

    osg::ref_ptr<osg::Image> createImage(const Render::ImageView& source, std::string_view filename)
    {
        if (auto data = Render::embeddedTexture(source))
            return textureImage(std::move(data));
        Log(Debug::Info) << "Invalid embedded texture in " << filename;
        return nullptr;
    }

    const char* textureName(Render::TextureRole role)
    {
        switch (role)
        {
            case Render::TextureRole::Diffuse:
                return "diffuseMap";
            case Render::TextureRole::Dark:
                return "darkMap";
            case Render::TextureRole::Detail:
                return "detailMap";
            case Render::TextureRole::Gloss:
                return "glossMap";
            case Render::TextureRole::Emissive:
                return "emissiveMap";
            case Render::TextureRole::Bump:
                return "bumpMap";
            case Render::TextureRole::Decal:
                return "decalMap";
        }
        throw std::logic_error("Unknown texture role");
    }

    osg::Matrix viewMatrix(const Render::CameraView& view)
    {
        const auto vector = [](const auto& v) { return osg::Vec3d(v[0], v[1], v[2]); };
        const auto eye = vector(view.mEye);
        return osg::Matrix::lookAt(eye, eye + vector(view.mForward), vector(view.mUp));
    }

    ProjectionMatrices projectionMatrices(const Render::Perspective& projection, bool reversedDepth)
    {
        const auto& [fov, nearClip, farClip, width, height, offset] = projection;
        const double aspect = projection.aspect();
        // OSG frustum culling always expects conventional depth, even when drawing with reversed Z.
        const osg::Matrix culling = osg::Matrix::perspective(fov, aspect, nearClip, farClip);
        ProjectionMatrices result{ culling,
            reversedDepth ? getReversedZProjectionMatrixAsPerspective(fov, aspect, nearClip, farClip) : culling };
        if (width != 0 && height != 0)
        {
            const auto translation = osg::Matrix::translate((offset[0] / width) * 2.0, (offset[1] / height) * 2.0, 0.0);
            result.mCulling.postMult(translation);
            result.mDrawing.postMult(translation);
        }
        return result;
    }
}
