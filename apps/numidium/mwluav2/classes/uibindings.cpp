#include "ui.hpp"

#include "../datatypes/layoutvalues.hpp"
#include "../enums/enums.hpp"
#include "services/fontservice.hpp"
#include "layoutbindings.hpp"
#include "widget.hpp"

#include <MyGUI_IFont.h>
#include <MyGUI_RenderManager.h>
#include <components/lua/sharedvalues.hpp>
#include <components/luav2/datatypes/math.hpp>
#include <components/vfs/pathutil.hpp>

namespace LuaV2
{
    using namespace LuaUtil::Binding;
    using Screen = UiRuntime::Screen;

    namespace
    {
        int indexWidget(lua_State* lua);
        int assignWidget(lua_State* lua);
        int getImageSize(lua_State* state);
        template <WidgetKind KindValue>
        void registerWidgetClass(lua_State* lua, const char* name, const std::shared_ptr<Screen>& screen);
        int indexMorrowind(lua_State* state);
        int indexImageResource(lua_State* state);
    }

    void UiRuntime::registerUiTypes(lua_State* lua)
    {
        const auto size = MyGUI::RenderManager::getInstance().getViewSize();
        setViewportSize(size.width, size.height);
        registerEnums(lua);
        beginMetatable(lua, imageResourceType);
        setFunction<indexImageResource>(lua, "__index");
        lua_setreadonly(lua, -1, true);
        lua_pop(lua, 1);
        registerLayoutValueTypes(lua);
        beginMetatable(lua, screenType);
        lua_pop(lua, 1);
        beginMetatable(lua, nodeType);
        setFunction<indexWidget>(lua, "__index");
        setFunction<assignWidget>(lua, "__newindex");
        lua_pop(lua, 1);
        registerSignalBindings(lua);
    }

    void UiRuntime::pushUi(lua_State* lua, const std::shared_ptr<Screen>& screen, int require)
    {
        lua_newtable(lua);
        registerWidgetClass<WidgetKind::Frame>(lua, "Frame", screen);
        registerWidgetClass<WidgetKind::TextLabel>(lua, "TextLabel", screen);
        registerWidgetClass<WidgetKind::TextBox>(lua, "TextBox", screen);
        if (screen->mContext.mApplication)
            registerWidgetClass<WidgetKind::ScriptSettingsPage>(lua, "ScriptSettingsPage", screen);
        registerWidgetClass<WidgetKind::ImageLabel>(lua, "ImageLabel", screen);
        registerWidgetClass<WidgetKind::VideoFrame>(lua, "VideoFrame", screen);
        registerWidgetClass<WidgetKind::Flex>(lua, "Flex", screen);
        registerWidgetClass<WidgetKind::Grid>(lua, "Grid", screen);
        registerLayoutValues(lua);
        lua_pushlightuserdata(lua, this);
        setFunction<getViewportSize>(lua, "GetViewportSize", 1);
        setFunction<getImageSize>(lua, "GetImageSize");
        lua_newtable(lua);
        lua_newtable(lua);
        lua_pushvalue(lua, require);
        setFunction<indexMorrowind>(lua, "__index", 1);
        lua_pushboolean(lua, false);
        lua_setfield(lua, -2, "__metatable");
        lua_setmetatable(lua, -2);
        lua_setreadonly(lua, -1, true);
        lua_setfield(lua, -2, "Morrowind");
        screen->addNode(lua, WidgetKind::Root);
        screen->mNodes.front()->mViewport = { mViewportWidth, mViewportHeight };
        lua_setfield(lua, -2, "Root");
        lua_setreadonly(lua, -1, true);
    }

    namespace
    {
        int getImageSize(lua_State* state)
        {
            const auto size = MyGUI::RenderManager::getInstance().getTextureSize(std::string(checkString(state, 1)));
            lua_pushinteger(state, size.width);
            lua_pushinteger(state, size.height);
            return 2;
        }

        int indexMorrowind(lua_State* state)
        {
            const auto key = checkString(state, 2);
            lua_pushvalue(state, lua_upvalueindex(1));
            lua_pushliteral(state, "scripts.numidium-v2.morrowind.ui.theme");
            call(state, 1, 1);
            pushString(state, key);
            lua_gettable(state, -2);
            return 1;
        }

        int indexImageResource(lua_State* state)
        {
            const auto& image = handle<ImageResource>(state, 1, imageResourceType);
            const auto key = checkString(state, 2);
            if (key == "Width")
                lua_pushinteger(state, image.size().width);
            else if (key == "Height")
                lua_pushinteger(state, image.size().height);
            else
                throw std::runtime_error(std::format("Unknown ImageResource property '{}'", key));
            return 1;
        }
    }

    int UiRuntime::getViewportSize(lua_State* state)
    {
        const auto& ui = *static_cast<UiRuntime*>(lua_touserdata(state, lua_upvalueindex(1)));
        lua_pushinteger(state, ui.mViewportWidth);
        lua_pushinteger(state, ui.mViewportHeight);
        return 2;
    }

    namespace
    {
        int height(const WidgetNode& node)
        {
            int result = 1;
            for (const WidgetNode* child : node.mChildren)
                result = std::max(result, 1 + height(*child));
            return result;
        }

        void setParent(lua_State* lua, WidgetNode& node, Screen& screen)
        {
            WidgetNode* parent = nullptr;
            if (!lua_isnil(lua, 3))
            {
                parent = handle<std::shared_ptr<WidgetNode>>(lua, 3, nodeType).get();
                if (parent->mDestroyed || parent->mScreen.lock().get() != &screen)
                    throw std::runtime_error("Parent must belong to this UI tree");
                int depth = 0;
                for (const WidgetNode* ancestor = parent; ancestor; ancestor = ancestor->mParent)
                {
                    if (ancestor == &node)
                        throw std::runtime_error("Parent would create a cycle");
                    ++depth;
                }
                if (depth + height(node) > 64)
                    throw std::runtime_error("UI tree exceeds the maximum depth of 64");
            }
            if (node.mParent != parent)
            {
                if (parent)
                    parent->mChildren.push_back(&node);
                if (node.mParent)
                    std::erase(node.mParent->mChildren, &node);
                screen.mHierarchyChanged |= node.mWidget != nullptr;
                node.mParent = parent;
            }
        }

        enum class NameSearch
        {
            FirstChild,
            AllChildren,
            FirstDescendant,
            AllDescendants,
            FirstAncestor,
            AllAncestors,
        };

        constexpr std::array<std::string_view, 6> nameSearchMethods{ "FindFirstChildByName", "FindAllChildrenByName",
            "FindFirstDescendantByName", "FindAllDescendantsByName", "FindFirstAncestorByName",
            "FindAllAncestorsByName" };

        int findByName(lua_State* lua)
        {
            const auto& node = *handle<std::shared_ptr<WidgetNode>>(lua, 1, nodeType);
            if (node.mDestroyed)
                throw std::runtime_error("UI object was destroyed");
            const auto name = checkString(lua, 2);
            const auto search = static_cast<NameSearch>(lua_tointeger(lua, lua_upvalueindex(1)));
            const bool all = search == NameSearch::AllChildren || search == NameSearch::AllDescendants
                || search == NameSearch::AllAncestors;
            if (all)
                lua_newtable(lua);

            int count = 0;
            const auto match = [&](const WidgetNode& candidate) {
                if (candidate.mName != name)
                    return false;
                candidate.mHandle.push(lua);
                if (all)
                    lua_rawseti(lua, -2, ++count);
                return !all;
            };
            if (search == NameSearch::FirstAncestor || search == NameSearch::AllAncestors)
            {
                for (const WidgetNode* parent = node.mParent; parent; parent = parent->mParent)
                    if (match(*parent))
                        return 1;
            }
            else
            {
                const bool descend = search == NameSearch::FirstDescendant || search == NameSearch::AllDescendants;
                const auto visit = [&](const auto& self, const WidgetNode& parent) -> bool {
                    for (const WidgetNode* child : parent.mChildren)
                        if (match(*child) || (descend && self(self, *child)))
                            return true;
                    return false;
                };
                if (visit(visit, node))
                    return 1;
            }
            if (!all)
                lua_pushnil(lua);
            return 1;
        }

        int destroyWidget(lua_State* state)
        {
            auto& target = *handle<std::shared_ptr<WidgetNode>>(state, 1, nodeType);
            if (target.mKind == WidgetKind::Root)
                throw std::runtime_error("Cannot destroy UI.Root");
            if (auto screen = target.mScreen.lock(); screen && !target.mDestroyed)
                screen->destroy(target);
            return 0;
        }

        int bringToFront(lua_State* state)
        {
            auto& node = *handle<std::shared_ptr<WidgetNode>>(state, 1, nodeType);
            if (node.mDestroyed || node.mKind != WidgetKind::Frame || !node.mOverlay)
                throw std::runtime_error("Expected a live overlay frame");
            node.mRaiseRequested = true;
            return 0;
        }

        int focusWidget(lua_State* state)
        {
            auto& button = *handle<std::shared_ptr<WidgetNode>>(state, 1, nodeType);
            if (button.mDestroyed || !button.mSelectable)
                throw std::runtime_error("Expected a live focusable UI control");
            button.mFocusRequested = true;
            return 0;
        }

        int indexWidget(lua_State* lua)
        {
            auto& node = *handle<std::shared_ptr<WidgetNode>>(lua, 1, nodeType);
            const auto key = checkString(lua, 2);
            if (key == "Destroy")
            {
                pushFunction<destroyWidget>(lua);
                return 1;
            }
            if (node.mDestroyed)
                throw std::runtime_error("UI object was destroyed");
            if (const auto method = std::find(nameSearchMethods.begin(), nameSearchMethods.end(), key);
                method != nameSearchMethods.end())
            {
                lua_pushinteger(lua, static_cast<int>(method - nameSearchMethods.begin()));
                pushFunction<findByName>(lua, 1);
                return 1;
            }
            if (const auto event = std::find(widgetSignalNames.begin(), widgetSignalNames.end(), key);
                event != widgetSignalNames.end()
                && (node.mKind == WidgetKind::TextBox || (key != "TextChanged" && key != "Submitted")))
            {
                const auto kind = static_cast<WidgetSignal>(event - widgetSignalNames.begin());
                auto& signal = node.mSignals[kind];
                if (!signal)
                    signal = std::make_shared<Signal>();
                pushUserdata(lua, signalType, SignalHandle{ node.mScreen, signal });
                return 1;
            }
            if (key == "BringToFront" && node.mKind == WidgetKind::Frame)
            {
                pushFunction<bringToFront>(lua);
                return 1;
            }
            if (key == "Focus" && node.mKind != WidgetKind::Root)
            {
                pushFunction<focusWidget>(lua);
                return 1;
            }
            if (key == "Name")
                pushString(lua, node.mName);
            else if (key == "Selectable")
                lua_pushboolean(lua, node.mSelectable);
            else if (key == "Cursor")
                pushCursor(lua, node.mCursor);
            else if (key == "Enabled")
                lua_pushboolean(lua, node.mEnabled);
            else if (key == "Opacity")
                lua_pushnumber(lua, node.mOpacity);
            else if (key == "Overlay" && node.mKind == WidgetKind::Frame)
                lua_pushboolean(lua, node.mOverlay);
            else if (key == "Parent")
                node.mParent ? node.mParent->mHandle.push(lua) : lua_pushnil(lua);
            else if (key == "Position")
                pushUserdata(lua, layoutVectorType, node.mPosition);
            else if (key == "Padding")
                pushUserdata(lua, insetsType, node.mPadding);
            else if (key == "FitWidthToContent")
                lua_pushboolean(lua, node.mFitWidthToContent);
            else if (key == "FitHeightToContent")
                lua_pushboolean(lua, node.mFitHeightToContent);
            else if (key == "ContributesToContentSize")
                lua_pushboolean(lua, node.mContributesToContentSize);
            else if (key == "Size")
            {
                const LayoutVector size = node.mKind == WidgetKind::Root
                    ? LayoutVector{ { 0, node.mViewport.width }, { 0, node.mViewport.height } }
                    : node.mSize;
                pushUserdata(lua, layoutVectorType, size);
            }
            else if (key == "AbsolutePosition" || key == "AbsoluteSize")
            {
                const auto coord = node.absoluteCoord();
                pushPixelVector(
                    lua, key == "AbsolutePosition" ? coord.point() : MyGUI::IntPoint(coord.width, coord.height));
            }
            else if (key == "Visible")
                lua_pushboolean(lua, node.mVisible);
            else if (key == "Rotation")
                lua_pushnumber(lua, node.mRotation);
            else if (key == "ZIndex")
                lua_pushinteger(lua, node.mZIndex);
            else if (key == "Source" && (node.mKind == WidgetKind::ImageLabel || node.mKind == WidgetKind::VideoFrame))
            {
                if (node.mImage.mTexture || node.mImage.mLive)
                    pushUserdata(lua, imageResourceType, node.mImage);
                else
                    pushString(lua, node.mSource);
            }
            else if (key == "TileHorizontal" && node.mKind == WidgetKind::ImageLabel)
                lua_pushboolean(lua, node.mTileHorizontal);
            else if (key == "TileVertical" && node.mKind == WidgetKind::ImageLabel)
                lua_pushboolean(lua, node.mTileVertical);
            else if (key == "Additive" && node.mKind == WidgetKind::ImageLabel)
                lua_pushboolean(lua, node.mAdditive);
            else if ((key == "UVOffset" || key == "UVSize") && node.mKind == WidgetKind::ImageLabel)
                Math::push(lua, key == "UVOffset" ? node.mUVOffset : node.mUVSize);
            else if (key == "ColorTint" && node.mKind == WidgetKind::ImageLabel)
                LuaUtil::pushMathValue(lua, node.mColorTint);
            else if (key == "PlaybackState" && node.mKind == WidgetKind::VideoFrame)
                pushString(lua, node.mPlaybackState);
            else if (key == "Looped" && node.mKind == WidgetKind::VideoFrame)
                lua_pushboolean(lua, node.mLooped);
            else if (key == "Stretch" && node.mKind == WidgetKind::VideoFrame)
                lua_pushboolean(lua, node.mStretchVideo);
            else if (key == "PageId" && node.mScriptView)
            {
                if (node.mScriptPage)
                    lua_pushnumber(lua, static_cast<double>(*node.mScriptPage));
                else
                    lua_pushnil(lua);
            }
            else if (key == "Text" && (node.mKind == WidgetKind::TextLabel || node.mKind == WidgetKind::TextBox))
                pushString(lua, node.mText);
            else if (key == "TextWrapped" && node.mKind == WidgetKind::TextLabel)
                lua_pushboolean(lua, node.mTextWrapped);
            else if (key == "Masked" && node.mKind == WidgetKind::TextBox)
                lua_pushboolean(lua, node.mMasked);
            else if (key == "MultiLine" && node.mKind == WidgetKind::TextBox)
                lua_pushboolean(lua, node.mMultiLine);
            else if (key == "Font" && (node.mKind == WidgetKind::TextLabel || node.mKind == WidgetKind::TextBox))
                pushString(lua, node.mFont);
            else if (key == "TextSize" && (node.mKind == WidgetKind::TextLabel || node.mKind == WidgetKind::TextBox))
                lua_pushinteger(lua, node.mTextSize ? *node.mTextSize : getUiFontHeight(getUiFont(node.mFont)));
            else if ((key == "TextAlignH" && node.mKind == WidgetKind::TextBox)
                || ((key == "TextAlignH" || key == "TextAlignV" || key == "TextAlignment")
                    && node.mKind == WidgetKind::TextLabel))
                pushAlignment(lua, key == "TextAlignV" ? node.mTextAlignV : node.mTextAlignH);
            else if (key == "TextColor" && (node.mKind == WidgetKind::TextLabel || node.mKind == WidgetKind::TextBox))
            {
                if (const auto* color = std::get_if<Misc::Color>(&node.mTextColor))
                    LuaUtil::pushMathValue(lua, *color);
                else if (const auto* rgb = std::get_if<unsigned int>(&node.mTextColor))
                    lua_pushinteger(lua, *rgb);
                else
                    lua_pushnil(lua);
            }
            else if (!pushLayoutProperty(lua, key, node.mLayout, node.mLayoutItem))
                throw std::runtime_error(std::format("Unknown UI property '{}'", key));
            return 1;
        }

        bool assignGeometry(lua_State* lua, WidgetNode& node, std::string_view key)
        {
            if (key == "Size")
                node.mSize = handle<LayoutVector>(lua, 3, layoutVectorType);
            else if (key == "Position")
                node.mPosition = handle<LayoutVector>(lua, 3, layoutVectorType);
            else if (key == "Padding")
                node.mPadding = handle<Insets>(lua, 3, insetsType);
            else if (key == "FitWidthToContent")
                node.mFitWidthToContent = checkBoolean(lua, 3);
            else if (key == "FitHeightToContent")
                node.mFitHeightToContent = checkBoolean(lua, 3);
            else if (key == "ContributesToContentSize")
                node.mContributesToContentSize = checkBoolean(lua, 3);
            else
                return false;
            return true;
        }

        int assignWidget(lua_State* lua)
        {
            auto& node = *handle<std::shared_ptr<WidgetNode>>(lua, 1, nodeType);
            const auto key = checkString(lua, 2);
            auto screen = node.mScreen.lock();
            if (!screen || node.mDestroyed)
                throw std::runtime_error("UI object was destroyed");
            if (key == "Name")
            {
                node.mName = checkString(lua, 3);
                return 0;
            }
            if (node.mKind == WidgetKind::Root)
                throw std::runtime_error("UI.Root is read-only");
            if (assignGeometry(lua, node, key) || assignLayoutProperty(lua, key, node.mLayout, node.mLayoutItem))
                return 0;
            if (key == "Parent")
                setParent(lua, node, *screen);
            else if (key == "Visible")
                node.mVisible = checkBoolean(lua, 3);
            else if (key == "Enabled")
                node.mEnabled = checkBoolean(lua, 3);
            else if (key == "Opacity")
            {
                const double value = checkNumber(lua, 3);
                if (!(value >= 0 && value <= 1))
                    throw std::runtime_error("Opacity must be between 0 and 1");
                node.mOpacity = static_cast<float>(value);
            }
            else if (key == "Overlay" && node.mKind == WidgetKind::Frame)
                node.mOverlay = checkBoolean(lua, 3);
            else if (key == "Selectable")
                node.mSelectable = checkBoolean(lua, 3);
            else if (key == "Cursor")
                node.mCursor = readCursor(lua, 3);
            else if (key == "ZIndex")
                node.mZIndex = checkInteger<unsigned short>(lua, 3);
            else if (key == "Source" && (node.mKind == WidgetKind::ImageLabel || node.mKind == WidgetKind::VideoFrame))
            {
                ImageResource image;
                std::string source;
                const auto* resource = static_cast<const ImageResource*>(testUserdata(lua, 3, imageResourceType));
                if (node.mKind == WidgetKind::ImageLabel && resource)
                    image = *resource;
                else if (node.mKind != WidgetKind::ImageLabel || !lua_isnil(lua, 3))
                    source = VFS::Path::Normalized(checkString(lua, 3)).value();
                if (node.mKind == WidgetKind::ImageLabel && source == node.mSource
                    && image.mTexture == node.mImage.mTexture && image.mLive == node.mImage.mLive)
                    return 0;
                node.mSource = std::move(source);
                node.mImage = std::move(image);
                node.mNaturalSize.reset();
                node.mSourceChanged = true;
                node.mPlaybackState = node.mSource.empty() ? "Stopped" : "Pending";
            }
            else if (node.mKind == WidgetKind::ImageLabel
                && (key == "TileHorizontal" || key == "TileVertical" || key == "Additive"))
            {
                bool& flag = key == "Additive" ? node.mAdditive
                    : key == "TileHorizontal" ? node.mTileHorizontal : node.mTileVertical;
                const bool value = checkBoolean(lua, 3);
                node.mSourceChanged |= flag != value;
                flag = value;
                return 0;
            }
            else if ((key == "UVOffset" || key == "UVSize") && node.mKind == WidgetKind::ImageLabel)
            {
                const auto value = Math::read<Math::Vector2>(lua, 3);
                if (!(value.x >= 0 && value.x <= 1 && value.y >= 0 && value.y <= 1))
                    throw std::runtime_error("Image UV components must be between zero and one");
                auto& field = key == "UVOffset" ? node.mUVOffset : node.mUVSize;
                if (field != value)
                {
                    field = value;
                    node.mUVChanged = true;
                }
                return 0;
            }
            else if (key == "ColorTint" && node.mKind == WidgetKind::ImageLabel)
            {
                const auto color = LuaUtil::readMathValue<Misc::Color>(lua, 3);
                if (!color)
                    throw std::runtime_error("ColorTint expects a Color");
                if (node.mColorTint == *color)
                    return 0;
                node.mColorTint = *color;
            }
            else if (key == "Looped" && node.mKind == WidgetKind::VideoFrame)
                node.mLooped = checkBoolean(lua, 3);
            else if (key == "Stretch" && node.mKind == WidgetKind::VideoFrame)
                node.mStretchVideo = checkBoolean(lua, 3);
            else if (key == "Rotation")
            {
                const auto value = checkNumber(lua, 3);
                if (!std::isfinite(value))
                    throw std::runtime_error("Rotation must be finite");
                node.mRotation = value;
            }
            else if (key == "PageId" && node.mScriptView)
                node.mScriptPage
                    = lua_isnil(lua, 3) ? std::nullopt : std::optional{ checkInteger<std::size_t>(lua, 3) };
            else if (key == "Masked" && node.mKind == WidgetKind::TextBox)
                node.mMasked = checkBoolean(lua, 3);
            else if (key == "MultiLine" && node.mKind == WidgetKind::TextBox)
                node.mMultiLine = checkBoolean(lua, 3);
            else if (key == "Text" && (node.mKind == WidgetKind::TextLabel || node.mKind == WidgetKind::TextBox))
            {
                node.mText = checkString(lua, 3);
                node.invalidateTextSize();
            }
            else if (key == "TextWrapped" && node.mKind == WidgetKind::TextLabel)
                node.mTextWrapped = checkBoolean(lua, 3);
            else if (key == "Font" && (node.mKind == WidgetKind::TextLabel || node.mKind == WidgetKind::TextBox))
            {
                const auto font = lua_isnil(lua, 3) ? std::string_view("Default") : checkString(lua, 3);
                getUiFont(font);
                node.mFont = font;
                node.invalidateTextSize();
            }
            else if (key == "TextSize" && (node.mKind == WidgetKind::TextLabel || node.mKind == WidgetKind::TextBox))
            {
                node.mTextSize = lua_isnil(lua, 3) ? std::nullopt : std::optional{ readTextSize(lua, 3) };
                node.invalidateTextSize();
            }
            else if (key == "TextColor" && (node.mKind == WidgetKind::TextLabel || node.mKind == WidgetKind::TextBox))
            {
                if (const auto color = LuaUtil::readMathValue<Misc::Color>(lua, 3))
                    node.mTextColor = *color;
                else
                {
                    const auto rgb = checkInteger<unsigned int>(lua, 3);
                    if (rgb > 0xffffff)
                        throw std::runtime_error("TextColor expects a Color or an RGB integer between 0 and 0xffffff");
                    node.mTextColor = rgb;
                }
            }
            else if ((key == "TextAlignH" && node.mKind == WidgetKind::TextBox)
                || ((key == "TextAlignH" || key == "TextAlignV" || key == "TextAlignment")
                    && node.mKind == WidgetKind::TextLabel))
            {
                const auto alignment = readAlignment(lua, 3);
                if (alignment == Alignment::Stretch)
                    throw std::runtime_error(std::format("{} must be Start, Center, or End", key));
                auto& axis = key == "TextAlignV" ? node.mTextAlignV : node.mTextAlignH;
                axis = alignment;
            }
            else
                throw std::runtime_error(std::format("Unknown or read-only UI property '{}'", key));
            node.mDirty = true;
            return 0;
        }

        template <WidgetKind KindValue>
        int create(lua_State* lua)
        {
            handle<std::shared_ptr<Screen>>(lua, lua_upvalueindex(1), screenType)->addNode(lua, KindValue);
            return 1;
        }

        template <WidgetKind KindValue>
        void registerWidgetClass(lua_State* lua, const char* name, const std::shared_ptr<Screen>& screen)
        {
            lua_newtable(lua);
            pushUserdata(lua, screenType, screen);
            setFunction<create<KindValue>>(lua, "new", 1);
            lua_setreadonly(lua, -1, true);
            lua_setfield(lua, -2, name);
        }
    }

    WidgetConnections& widgetConnections(lua_State* lua, int index, const std::shared_ptr<UiRuntime::Screen>& screen)
    {
        auto& owner = *handle<std::shared_ptr<WidgetNode>>(lua, index, nodeType);
        if (owner.mDestroyed || owner.mScreen.lock() != screen)
            throw std::runtime_error("Connection owner must be a live widget in this UI tree");
        return owner.mOwnedConnections;
    }

}
