#ifndef NUMIDIUM_MWLUAV2_CLASSES_WIDGET_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_WIDGET_HPP

#include "../bindingcontext.hpp"
#include "../datatypes/imageresource.hpp"
#include "../layoutengine/layoutnode.hpp"
#include "../layoutengine/myguirenderer.hpp"
#include "services/cursorservice.hpp"
#include "services/scriptsettingsservice.hpp"

#include <glm/vec2.hpp>

#include <memory>

#include <components/misc/color.hpp>

namespace MyGUI
{
    class EditBox;
    class Widget;
}

namespace MWGui
{
    class VideoWidget;
}

namespace MyGUIPlatform
{
    class GuiTexture;
}

namespace LuaV2
{
    inline constexpr char nodeType[] = "LuaV2.UI.Widget";

    enum class WidgetKind
    {
        Root,
        Frame,
        TextLabel,
        TextBox,
        ScriptSettingsPage,
        ImageLabel,
        VideoFrame,
        Flex,
        Grid
    };

    enum class WidgetSignal
    {
        InputBegan,
        InputChanged,
        InputEnded,
        PointerDown,
        PointerUp,
        PointerMove,
        PointerEnter,
        PointerLeave,
        PointerWheel,
        PointerWheelForward,
        PointerWheelBackward,
        TouchDown,
        TouchUp,
        TouchMove,
        TouchTap,
        InputCancelled,
        KeyDown,
        KeyUp,
        KeyRepeated,
        TextInput,
        CompositionChanged,
        GamepadButtonDown,
        GamepadButtonUp,
        GamepadAxisChanged,
        SelectionGained,
        SelectionLost,
        TextChanged,
        Submitted,
        Count,
    };

    inline constexpr std::array<std::string_view, static_cast<std::size_t>(WidgetSignal::Count)> widgetSignalNames{
        "InputBegan", "InputChanged", "InputEnded", "PointerDown", "PointerUp", "PointerMove", "PointerEnter",
        "PointerLeave", "PointerWheel", "PointerWheelForward", "PointerWheelBackward", "TouchDown", "TouchUp",
        "TouchMove", "TouchTap", "InputCancelled", "KeyDown", "KeyUp", "KeyRepeated", "TextInput", "CompositionChanged",
        "GamepadButtonDown", "GamepadButtonUp", "GamepadAxisChanged", "SelectionGained", "SelectionLost",
        "TextChanged", "Submitted"
    };

    struct WidgetNode : LayoutNode, std::enable_shared_from_this<WidgetNode>
    {
        explicit WidgetNode(WidgetKind kind);
        ~WidgetNode() override;
        void selectionGained(MyGUI::Widget*, MyGUI::Widget*);
        void selectionLost(MyGUI::Widget*, MyGUI::Widget*);
        void textChanged(MyGUI::EditBox*);
        void textSubmitted(MyGUI::EditBox*);
        void queueText(WidgetSignal kind);
        void queueInput(WidgetSignal kind, const InputEvent& event, std::optional<MyGUI::FloatPoint> point = {});
        void queueSelection(WidgetSignal kind);
        bool picksInput() const;
        std::size_t childCount() const override { return mChildren.size(); }
        const WidgetNode& childAt(std::size_t index) const override { return *mChildren[index]; }
        LayoutSize naturalSize() const override;
        LayoutSize wrappedSize(int width) const override;

        struct WrappedText
        {
            int mWidth;
            std::string mCaption;
            LayoutSize mSize;

            bool fits(int width) const
            {
                return width == mWidth || (width >= mSize.mWidth && width < mWidth);
            }
        };

        void invalidateTextSize();
        const WrappedText& wrappedText(int width) const;
        MyGUI::IntCoord absoluteCoord() const;

        WidgetKind mKind;
        std::weak_ptr<UiRuntime::Screen> mScreen;
        std::map<WidgetSignal, std::shared_ptr<Signal>> mSignals;
        WidgetConnections mOwnedConnections;
        LuaUtil::Binding::RegistryRef mHandle;
        WidgetNode* mParent = nullptr;
        // Native ownership can lag behind Luau until the next screen commit.
        WidgetNode* mRenderedParent = nullptr;
        std::vector<WidgetNode*> mChildren;
        MyGUI::Widget* mWidget = nullptr;
        CursorHandle mCursor;
        MWGui::VideoWidget* mVideo = nullptr;
        std::unique_ptr<MyGUIPlatform::GuiTexture> mImageOverride;
        ImageResource mImage;
        std::shared_ptr<MyGUI::ITexture> mDisplayedImage;
        std::string mName;
        std::string mText;
        bool mMasked = false;
        bool mMultiLine = false;
        std::optional<std::size_t> mScriptPage;
        std::optional<ScriptSettingsView> mScriptView;
        std::string mFont = "Default";
        std::optional<int> mTextSize;
        mutable std::optional<MyGUI::IntSize> mNaturalSize;
        mutable std::unique_ptr<WrappedText> mWrappedText;
        mutable std::unique_ptr<WrappedText> mPreviousWrap;
        Alignment mTextAlignH = Alignment::Start;
        Alignment mTextAlignV = Alignment::End;
        std::variant<std::monostate, unsigned int, Misc::Color> mTextColor;
        Misc::Color mColorTint{ 1.f, 1.f, 1.f, 1.f };
        std::string mSource;
        std::string_view mPlaybackState = "Stopped";
        MyGUI::IntSize mViewport;
        double mRotation = 0;
        float mOpacity = 1.f;
        bool mOverlay = false;
        bool mRaiseRequested = false;
        int mZIndex = 0;
        bool mDirty = true;
        bool mDestroyed = false;
        bool mLooped = false;
        bool mStretchVideo = false;
        bool mSourceChanged = false;
        glm::dvec2 mUVOffset{ 0.0 };
        glm::dvec2 mUVSize{ 1.0 };
        bool mUVChanged = false;
        bool mTileHorizontal = false;
        bool mTileVertical = false;
        bool mAdditive = false;
        bool mFocusRequested = false;
        bool mEnabled = true;
        bool mSelectable = false;
    };

    struct PendingSignal
    {
        std::shared_ptr<Signal> mSignal;
        EventArgument mValue;
    };

    struct UiRuntime::Screen : std::enable_shared_from_this<UiRuntime::Screen>
    {
        Screen(bool application, UiRuntime& runtime, const VFS::Manager* vfs);
        void addNode(lua_State* lua, WidgetKind kind);
        void destroy(WidgetNode& node);
        void close();
        void dispatch(lua_State* lua, float dt, bool visible);
        void commit(bool visible);
        void clearViewports();
        std::vector<std::weak_ptr<LiveImage>> mViewports;

        UiRuntime& mRuntime;
        MyGuiRenderer mRenderer;
        BindingContext mContext;
        std::vector<std::shared_ptr<WidgetNode>> mNodes;
        std::vector<PendingSignal> mPendingSignals;
        std::shared_ptr<Signal> mNotification;
        UiLayer mLayer = UiLayer::Standard;
        void selectLayer(UiLayer layer);
        bool mHierarchyChanged = false;
    };

}

#endif
