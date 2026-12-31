#ifndef NUMIDIUM_MWRENDER_ACTORAPPEARANCE_HPP
#define NUMIDIUM_MWRENDER_ACTORAPPEARANCE_HPP

#include "actoranimator.hpp"
#include "facegenappearance.hpp"
#include <set>

namespace MWRender::Replica
{
    struct StrandRule
    {
        std::string mLookup, mHeightSuffix, mLayerSuffix;
        Render::StrandMaterial mMaterial;
        bool operator==(const StrandRule& other) const
        {
            return mLookup == other.mLookup && mHeightSuffix == other.mHeightSuffix
                && mLayerSuffix == other.mLayerSuffix && mMaterial.mTransmission == other.mMaterial.mTransmission
                && mMaterial.mHighlight == other.mMaterial.mHighlight && mMaterial.mWrap == other.mMaterial.mWrap
                && mMaterial.mLayerStrength == other.mMaterial.mLayerStrength;
        }
    };

    struct Socket
    {
        bool operator==(const Socket&) const = default;
        std::string mRest;
        std::string mFixedBranch;
    };

    struct Outfit
    {
        const ActorRig* mRig = nullptr;
        bool mEditable = false;
        int mWeaponType = -1;
        std::map<Path, Socket> mSockets;
        std::vector<Render::Attachment> mParts;
        std::map<Path, Path> mTextures, mReplacements, mFaceTextures;
        std::map<Path, StrandRule> mStrands;
        std::map<Path, glm::vec3> mTints, mSpecularTints;
        std::vector<float> mSymmetric, mAsymmetric, mTextureWeights;
        std::string mAgeSuffix, mMorphName, mDetailLow, mDetailHigh;
        float mDetailBlend = 0;
        Path mHeadReference;
        Path mMorphModel;
        float mAge = 0, mMorphAmount = 0;
        glm::dvec3 mScale{ 1. };
    };

    struct Part
    {
        std::vector<std::string> mBranch;
        std::string mParentBone;
        std::shared_ptr<const Render::Mesh> mMesh;
        Render::Surface mSurface;
        std::shared_ptr<Render::MorphState> mEdit;
        bool mVariants = false;
        bool mUnlit = false;
        glm::mat4 mSocketBind{ 1.f };
        glm::mat4 mBind{ 1.f };
    };

    std::vector<float> weights(lua_State* lua, const char* key);
    class ActorAppearance
    {
        Resource::ResourceSystem& mResources;
        Render::Hierarchy& mParent;
        FaceGenAppearance mFaceGen;
        std::uint64_t mNextId = 1;
        std::vector<size_t> mFree;
        ActorRig mBodyRig, mViewRig;
        std::map<Path, ActorRig> mRigs;
        Path mDefaultSkeleton;
        std::set<std::string, std::less<>> mViewBones;
        std::map<Path, std::vector<Part>> mTemplates;
        std::map<std::pair<Path, Path>, Render::TexturePtr> mStrandDetails;
        LuaUtil::Binding::RegistryRef mResolve;
        std::string mHead;
        std::map<std::pair<Path, size_t>, Nif::Expressions> mExpressions;
        std::vector<std::string> mPhonemes;
        Outfit describe(lua_State* lua, const LuaV2::World& world, std::string_view record, std::string_view ref,
            const LuaV2::Attributes& attributes, bool firstPerson, const Slots& slots);
        void applyStrands(Render::Surface& surface, const StrandRule& rule);
        bool restrictViewMesh(Part& part) const;
        bool retain(Actor& actor, std::span<Instance> old, size_t index, const Outfit& outfit, bool faceChanged);
        void create(Actor& actor, const Outfit& outfit, std::string_view record);

    public:
        ActorAppearance(lua_State* lua, Resource::ResourceSystem& resources, Render::Hierarchy& parent);
        void build(lua_State* lua, Actor& actor, const LuaV2::World& world, std::string_view id,
            std::string_view record, std::string_view ref, const LuaV2::Attributes& attributes);
        void animateFace(Actor& actor, std::string_view lip, float time, std::string_view expression,
            float intensity, float dt);
        size_t allocate();
        void release(size_t index);
    };
}

#endif
