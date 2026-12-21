#include <algorithm>

#include <osg/Geometry>
#include <osg/Group>

#include <components/debug/debuglog.hpp>
#include <components/sceneutil/depth.hpp>
#include <components/sceneutil/material.hpp>

#include <osg/PolygonMode>
#include <osg/PolygonOffset>
#include <osg/StateSet>

#include "collisiondebugdraw.hpp"
#include "vismask.hpp"

#include <components/resource/resourcesystem.hpp>
#include <components/resource/scenemanager.hpp>

#include "../mwbase/environment.hpp"

namespace MWRender
{

    DebugDrawer::DebugDrawer(osg::ref_ptr<osg::Group> parentNode)
        : mParentNode(std::move(parentNode))
    {
        DebugDrawer::setDebugMode(0);
    }

    void DebugDrawer::createGeometry()
    {
        if (!mLinesGeometry)
        {
            mLinesGeometry = new osg::Geometry;
            mTrisGeometry = new osg::Geometry;
            mLinesGeometry->setNodeMask(Mask_Debug);
            mTrisGeometry->setNodeMask(Mask_Debug);

            mLinesVertices = new osg::Vec3Array;
            mTrisVertices = new osg::Vec3Array;
            mLinesColors = new osg::Vec4Array;

            mLinesDrawArrays = new osg::DrawArrays(osg::PrimitiveSet::LINES);
            mTrisDrawArrays = new osg::DrawArrays(osg::PrimitiveSet::TRIANGLES);

            mLinesGeometry->setUseDisplayList(false);
            mLinesGeometry->setVertexArray(mLinesVertices);
            mLinesGeometry->setColorArray(mLinesColors);
            mLinesGeometry->setColorBinding(osg::Geometry::BIND_PER_VERTEX);
            mLinesGeometry->setDataVariance(osg::Object::DYNAMIC);
            mLinesGeometry->addPrimitiveSet(mLinesDrawArrays);

            mTrisGeometry->setUseDisplayList(false);
            mTrisGeometry->setVertexArray(mTrisVertices);
            mTrisGeometry->setDataVariance(osg::Object::DYNAMIC);
            osg::ref_ptr<osg::Vec4Array> triColors = new osg::Vec4Array;
            triColors->push_back({ 1, 1, 1, 1 });
            mTrisGeometry->setColorArray(triColors, osg::Array::BIND_OVERALL);
            mTrisGeometry->addPrimitiveSet(mTrisDrawArrays);

            mParentNode->addChild(mLinesGeometry);
            mParentNode->addChild(mTrisGeometry);

            auto* stateSet = new osg::StateSet;
            stateSet->setAttributeAndModes(
                new osg::PolygonMode(osg::PolygonMode::FRONT_AND_BACK, osg::PolygonMode::LINE),
                osg::StateAttribute::ON);
            stateSet->setAttributeAndModes(new osg::PolygonOffset(
                SceneUtil::AutoDepth::isReversed() ? 1.f : -1.f, SceneUtil::AutoDepth::isReversed() ? 1.f : -1.f));
            osg::ref_ptr<SceneUtil::Material> material
                = new SceneUtil::Material({ .mVertexColorMode = SceneUtil::VertexColorModes::AmbientAndDiffuse });
            stateSet->setAttribute(material);
            mLinesGeometry->setStateSet(stateSet);
            mTrisGeometry->setStateSet(stateSet);

            MWBase::Environment::get().getResourceSystem()->getSceneManager()->recreateShaders(mLinesGeometry, "debug");
            MWBase::Environment::get().getResourceSystem()->getSceneManager()->recreateShaders(mTrisGeometry, "debug");
        }
    }

    void DebugDrawer::destroyGeometry()
    {
        if (mLinesGeometry)
        {
            mParentNode->removeChild(mLinesGeometry);
            mParentNode->removeChild(mTrisGeometry);
            mLinesGeometry = nullptr;
            mLinesVertices = nullptr;
            mLinesColors = nullptr;
            mLinesDrawArrays = nullptr;
            mTrisGeometry = nullptr;
            mTrisVertices = nullptr;
            mTrisDrawArrays = nullptr;
        }
    }

    DebugDrawer::~DebugDrawer()
    {
        destroyGeometry();
    }

    void DebugDrawer::draw(const Physics::WorldQueries& world, std::optional<float> water)
    {
        if (!mDebugOn)
            return;
        mLinesVertices->clear();
        mTrisVertices->clear();
        mLinesColors->clear();
        osg::BoundingBox bounds;
        const auto append = [&](Physics::Point p) {
            const osg::Vec3f vertex(p.mX, p.mY, p.mZ);
            mTrisVertices->push_back(vertex);
            bounds.expandBy(vertex);
        };
        world.debugTriangles([&](Physics::Point a, Physics::Point b, Physics::Point c) {
            append(a);
            append(b);
            append(c);
        });
        if (water && bounds.valid())
        {
            for (unsigned int i : { 0, 1, 1, 3, 3, 2, 2, 0 })
            {
                const auto corner = bounds.corner(i);
                mLinesVertices->push_back({ corner.x(), corner.y(), *water });
                mLinesColors->push_back({ 0, 0.5f, 1, 1 });
            }
        }
        showCollisions();
        mLinesDrawArrays->setCount(static_cast<GLsizei>(mLinesVertices->size()));
        mTrisDrawArrays->setCount(static_cast<GLsizei>(mTrisVertices->size()));
        mLinesVertices->dirty();
        mTrisVertices->dirty();
        mLinesColors->dirty();
        mLinesGeometry->dirtyBound();
        mTrisGeometry->dirtyBound();
    }

    void DebugDrawer::showCollisions()
    {
        const auto now = std::chrono::steady_clock::now();
        for (auto& [from, to, created] : mCollisionViews)
        {
            if (now - created < std::chrono::seconds(2))
            {
                mLinesVertices->push_back(from);
                mLinesVertices->push_back(to);
                mLinesColors->push_back({ 1, 0, 0, 1 });
                mLinesColors->push_back({ 1, 0, 0, 1 });
            }
        }
        mCollisionViews.erase(
            std::remove_if(mCollisionViews.begin(), mCollisionViews.end(),
                [&now](const CollisionView& view) { return now - view.mCreated >= std::chrono::seconds(2); }),
            mCollisionViews.end());
    }

    void DebugDrawer::setDebugMode(bool enabled)
    {
        mDebugOn = enabled;
        if (enabled)
            createGeometry();
        else
            destroyGeometry();
    }
}
