#ifndef NUMIDIUM_MWLUAV2_LAYOUTENGINE_MYGUIRENDERER_HPP
#define NUMIDIUM_MWLUAV2_LAYOUTENGINE_MYGUIRENDERER_HPP

#include <memory>
#include <span>

#include <MyGUI_Types.h>

namespace MyGUI
{
    class Widget;
}

namespace VFS
{
    class Manager;
}

namespace LuaV2
{
    struct WidgetNode;

    enum class UiLayer
    {
        Standard,
        Loading,
        PassiveOverlay
    };

    class MyGuiRenderer
    {
    public:
        explicit MyGuiRenderer(const VFS::Manager* vfs)
            : mVfs(vfs)
        {
        }

        using Nodes = std::span<const std::shared_ptr<WidgetNode>>;
        void clear(Nodes nodes);
        void prune(Nodes nodes);
        void setModalRoot(const WidgetNode* root) { mModalRoot = root; }
        void apply(Nodes nodes, UiLayer layer, bool visible);

    private:
        void updateWidgets(WidgetNode& parent);
        void createWidget(WidgetNode& node, MyGUI::Widget& parent, const MyGUI::IntCoord& coord);
        void startVideo(WidgetNode& node);
        void updateImage(WidgetNode& node, const MyGUI::IntCoord& coord, bool resized);
        void updateVideo(WidgetNode& node);

        const WidgetNode* mModalRoot = nullptr;
        const VFS::Manager* mVfs;
        MyGUI::Widget* mView = nullptr;
        bool mTextureChanged = false;
    };
}

#endif
