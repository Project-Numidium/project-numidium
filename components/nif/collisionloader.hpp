#ifndef NUMIDIUM_COMPONENTS_NIF_COLLISIONLOADER_HPP
#define NUMIDIUM_COMPONENTS_NIF_COLLISIONLOADER_HPP

#include <cassert>
#include <components/misc/vector.hpp>
#include <map>
#include <memory>
#include <set>
#include <string>

#include <components/debug/debuglog.hpp>
#include <components/nif/niffile.hpp>
#include <components/resource/collisionshape.hpp>

namespace Nif
{
    // Split the scale from the basis without losing reflections in collision meshes.
    Misc::Vec3f extractCollisionScale(glm::mat4& matrix);

    struct NiAVObject;
    struct NiNode;
    struct Parent;

    /**
     *Import collision geometry from a NIF file.
     */
    class CollisionLoader
    {
    public:
        void warn(const std::string& msg) { Log(Debug::Warning) << "NIFLoader: Warn: " << msg; }

        [[noreturn]] void fail(const std::string& msg)
        {
            Log(Debug::Error) << "NIFLoader: Fail: " << msg;
            abort();
        }

        std::shared_ptr<Resource::CollisionShape> load(Nif::FileView file);
        // Only needed when a dedicated collision node replaces the visible triangles.
        std::shared_ptr<Resource::CollisionShape> loadInteractionMesh(Nif::FileView file);
        std::shared_ptr<Resource::CollisionShape> loadVisualMesh(Nif::FileView file);

    private:
        bool findBoundingBox(const Nif::NiAVObject& node);

        struct HandleNodeArgs
        {
            bool mHasMarkers{ false };
            bool mHasTriMarkers{ false };
            bool mAnimated{ false };
            bool mGenerateCollision{ false };
            bool mVisibleOnly{ false };
            bool mAuthoredCollision{ false };
            bool mAvoid{ false };
            const Nif::NiNode* mCollisionNode{ nullptr };
        };

        void handleRoot(Nif::FileView nif, const Nif::NiAVObject& node, HandleNodeArgs args);
        void handleNode(const Nif::NiAVObject& node, const Nif::Parent* parent, HandleNodeArgs args);
        void handleGeometry(const Nif::NiAVObject& nifNode, const Nif::Parent* parent, HandleNodeArgs args);

        std::shared_ptr<Resource::CollisionShape> mShape;
    };

}

#endif
