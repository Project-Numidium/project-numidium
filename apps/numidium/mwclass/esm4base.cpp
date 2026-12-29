#include "esm4base.hpp"
#include <components/misc/rotation.hpp>
#include <components/misc/vector.hpp>

#include <cmath>

#include <MyGUI_TextIterator.h>
#include <MyGUI_UString.h>

#include <components/sceneutil/placement.hpp>
#include <components/vfs/pathutil.hpp>

#include "../mwgui/tooltips.hpp"

#include "../mwrender/objects.hpp"
#include "../mwrender/renderinginterface.hpp"
#include "../mwrender/vismask.hpp"

#include "../mwphysics/physicssystem.hpp"
#include "../mwworld/ptr.hpp"

namespace MWClass
{
    namespace
    {
        bool isSpeedTree(VFS::Path::NormalizedView model)
        {
            constexpr VFS::Path::ExtensionView spt("spt");
            return model.extension() == spt;
        }
    }

    void ESM4Impl::insertObjectRendering(
        const MWWorld::Ptr& ptr, const std::string& model, MWRender::RenderingInterface& renderingInterface)
    {
        if (!model.empty())
        {
            renderingInterface.getObjects().insertModel(ptr, model);
            ptr.getRefData().getBaseNode()->setNodeMask(MWRender::Mask_Static);
        }
    }

    void ESM4Impl::insertObjectPhysics(const MWWorld::Ptr& ptr, const std::string& model,
        const Misc::Rotation& rotation, MWPhysics::PhysicsSystem& physics)
    {
        physics.addObject(ptr, VFS::Path::toNormalized(model), rotation, MWPhysics::CollisionType_World);
    }

    MWGui::ToolTipInfo ESM4Impl::getToolTipInfo(std::string_view name, int count)
    {
        MWGui::ToolTipInfo info;
        info.caption = MyGUI::TextIterator::toTagsString(MyGUI::UString(name)) + MWGui::ToolTips::getCountString(count);
        return info;
    }

    Misc::Vec3f ESM4Impl::getTreeModelScale(const ESM4::Tree& tree)
    {
        if (!isSpeedTree(tree.mModel.getNormalized()))
            return Misc::Vec3f(1.f, 1.f, 1.f);
        // A missing or broken BNAM would give a degenerate transform and divide paging's LOD distances by zero
        const auto isValid = [](float v) { return std::isfinite(v) && v > 0.f; };
        if (!isValid(tree.mBillboardWidth) || !isValid(tree.mBillboardHeight))
            return Misc::Vec3f(1.f, 1.f, 1.f);
        return Misc::Vec3f(tree.mBillboardWidth, tree.mBillboardWidth, tree.mBillboardHeight);
    }

    void ESM4Tree::adjustScale(const MWWorld::ConstPtr& ptr, Misc::Vec3f& scale, bool rendering) const
    {
        if (rendering)
            scale = Misc::componentMultiply(scale, ESM4Impl::getTreeModelScale(*ptr.get<ESM4::Tree>()->mBase));
    }
}
