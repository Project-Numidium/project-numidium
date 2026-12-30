#include "myguirenderer.hpp"

#include "../classes/services/fontservice.hpp"
#include "../classes/widget.hpp"

#include <array>
#include <cmath>
#include <numbers>
#include <utility>
#include <vector>

#include <MyGUI_EditBox.h>
#include <MyGUI_Gui.h>
#include <MyGUI_IFont.h>
#include <MyGUI_ImageBox.h>
#include <MyGUI_InputManager.h>
#include <MyGUI_RenderManager.h>
#include <MyGUI_ScrollView.h>
#include <MyGUI_SkinManager.h>
#include <MyGUI_TextBox.h>
#include <MyGUI_TextIterator.h>


#include <components/debug/debuglog.hpp>
#include <components/myguiplatform/myguitexture.hpp>
#include <components/vfs/manager.hpp>

#include "../../mwbase/environment.hpp"
#include "../../mwbase/windowmanager.hpp"
#include "../../mwgui/videowidget.hpp"

namespace LuaV2
{
    namespace
    {
        MyGUI::Colour toGuiRgb(const Misc::Color& color)
        {
            return { color.r(), color.g(), color.b() };
        }

        void registerWidget(WidgetNode& node)
        {
            node.mWidget->setUserData(&node);
            node.mWidget->eventKeySetFocus += MyGUI::newDelegate(&node, &WidgetNode::selectionGained);
            node.mWidget->eventKeyLostFocus += MyGUI::newDelegate(&node, &WidgetNode::selectionLost);
        }

        bool isAncestor(const WidgetNode& ancestor, const WidgetNode& node)
        {
            for (auto* current = &node; current; current = current->mParent)
                if (current == &ancestor)
                    return true;
            return false;
        }

        void updatePicking(WidgetNode& node, const WidgetNode* modal, bool interactive = true)
        {
            // Keep the ancestor path enabled for layout and picking, but restrict focus to the modal subtree.
            const bool inside = !modal || isAncestor(*modal, node);
            const bool ancestor = !inside && isAncestor(node, *modal);
            const bool enabled = interactive && node.mEnabled && (inside || ancestor);
            if (enabled != node.mWidget->getEnabled())
                node.mWidget->setEnabled(enabled);
            const bool picksInput = (inside && node.picksInput()) || (ancestor && !node.mParent);
            node.mWidget->setNeedMouseFocus(picksInput);
            node.mWidget->setInheritsPick(!picksInput);
            if ((!inside || !node.mSelectable) && node.mWidget->getNeedKeyFocus()
                && MyGUI::InputManager::getInstance().getKeyFocusWidget() == node.mWidget)
                MyGUI::InputManager::getInstance().setKeyFocusWidget(nullptr);
            node.mWidget->setNeedKeyFocus(inside && node.mSelectable);
        }

        void applyTextColor(const WidgetNode& node, MyGUI::TextBox& text)
        {
            if (const auto* color = std::get_if<Misc::Color>(&node.mTextColor))
                text.setTextColour(toGuiRgb(*color));
            else if (const auto* rgb = std::get_if<unsigned int>(&node.mTextColor))
            {
                text.setTextColour(MyGUI::Colour(static_cast<float>(*rgb >> 16) / 255.f,
                    static_cast<float>((*rgb >> 8) & 255) / 255.f, static_cast<float>(*rgb & 255) / 255.f));
            }
        }

        void applyStyle(WidgetNode& node)
        {
            if (node.mKind == WidgetKind::Frame)
                node.mWidget->setWidgetStyle(
                    node.mOverlay ? MyGUI::WidgetStyle::Overlapped : MyGUI::WidgetStyle::Child);
            node.mWidget->setVisible(node.mVisible);
            node.mWidget->setAlpha(node.mOpacity);
            // MyGUI maintains the depth of raised overlays as part of its pointer picking order.
            if (!node.mOverlay || node.mZIndex != 0)
                node.mWidget->setDepth(-node.mZIndex);
            node.mWidget->setRotation(static_cast<float>(std::fmod(node.mRotation, 360.) * (std::numbers::pi / 180.)));
            if (node.mKind == WidgetKind::ImageLabel)
                node.mWidget->setColour(toGuiRgb(node.mColorTint));
            else if (node.mKind == WidgetKind::TextBox)
            {
                auto* editor = node.mWidget->castType<MyGUI::EditBox>();
                if (node.mFont != "Default")
                {
                    const auto& font = getUiFont(node.mFont);
                    if (editor->getFontName() != font.getResourceName())
                        editor->setFontName(font.getResourceName());
                }
                if (node.mTextSize && editor->getFontHeight() != *node.mTextSize)
                    editor->setFontHeight(*node.mTextSize);
                applyTextColor(node, *editor);
                if (editor->getEditPassword() != node.mMasked)
                    editor->setEditPassword(node.mMasked);
                const bool multiline = node.mMultiLine && !node.mMasked;
                if (editor->getEditMultiLine() != multiline)
                {
                    editor->setEditMultiLine(multiline);
                    editor->setEditWordWrap(multiline);
                }
                constexpr std::array horizontal{ MyGUI::Align::Left, MyGUI::Align::HCenter, MyGUI::Align::Right };
                const auto alignment = horizontal[static_cast<std::size_t>(node.mTextAlignH)]
                    | (multiline ? MyGUI::Align::Top : MyGUI::Align::VCenter);
                if (editor->getTextAlign() != alignment)
                    editor->setTextAlign(alignment);
                if (editor->getOnlyText().asUTF8() != node.mText)
                    editor->setOnlyText(node.mText);
            }
            else if (auto* text = node.mWidget->castType<MyGUI::TextBox>(false))
            {
                const auto& font = getUiFont(node.mFont);
                if (text->getFontName() != font.getResourceName())
                    text->setFontName(node.mFont);
                const int textSize = node.mTextSize.value_or(getUiFontHeight(font));
                if (text->getFontHeight() != textSize)
                    text->setFontHeight(textSize);
                constexpr std::array horizontal{ MyGUI::Align::Left, MyGUI::Align::HCenter, MyGUI::Align::Right };
                constexpr std::array vertical{ MyGUI::Align::Top, MyGUI::Align::VCenter, MyGUI::Align::Bottom };
                const auto area = node.mPadding.inset({ text->getWidth(), text->getHeight() });
                const MyGUI::IntCoord region(area.mLeft, area.mTop, area.mWidth, area.mHeight);
                if (text->getTextRegion() != region)
                {
                    auto* surface = text->getSubWidgetText();
                    surface->setCoord(region);
                    surface->_setAlign(text->getSize());
                }
                const auto& caption = node.mTextWrapped ? node.wrappedText(area.mWidth).mCaption : node.mText;
                text->setCaption(MyGUI::TextIterator::toTagsString(caption));
                text->setTextAlign(horizontal[static_cast<std::size_t>(node.mTextAlignH)]
                    | vertical[static_cast<std::size_t>(node.mTextAlignV)]);
                applyTextColor(node, *text);
            }
        }

        void releaseWidget(WidgetNode& node)
        {
            node.mWidget = nullptr;
            node.mRenderedParent = nullptr;
            node.mVideo = nullptr;
            if (node.mScriptView)
                node.mScriptView->clear();
            node.mImageOverride.reset();
            node.mDisplayedImage.reset();
        }
    }

    void MyGuiRenderer::clear(Nodes nodes)
    {
        if (!mView)
            return;
        if (auto* gui = MyGUI::Gui::getInstancePtr())
            gui->destroyWidget(mView);
        mView = nullptr;
        for (const auto& node : nodes)
            releaseWidget(*node);
    }

    void MyGuiRenderer::prune(Nodes nodes)
    {
        // apply() has already attached every reachable widget to its final parent.
        // A remaining mismatch disconnects the entire native branch, even if
        // Luau has already cleared its child list or the screen is hidden.
        std::vector<WidgetNode*> retired;
        for (const auto& node : nodes)
        {
            if (!node->mWidget)
                continue;
            const WidgetNode* branch = nullptr;
            for (auto* current = node.get(); current; current = current->mRenderedParent)
                if (current->mRenderedParent != current->mParent)
                    branch = current;
            if (!branch)
                continue;
            // MyGUI destroys descendants recursively. Only destroy the highest
            // disconnected widget, then release resources after native teardown.
            if (branch == node.get())
                MyGUI::Gui::getInstance().destroyWidget(node->mWidget);
            retired.push_back(node.get());
        }
        for (auto* node : retired)
            releaseWidget(*node);
    }

    void MyGuiRenderer::apply(Nodes nodes, UiLayer layer, bool visible)
    {
        WidgetNode& root = *nodes.front();
        if (!visible || (root.mChildren.empty() && !root.picksInput()))
        {
            if (mView)
                mView->setVisible(false);
            for (const auto& node : nodes)
            {
                if (node->mVideo && node->mPlaybackState == "Playing" && !node->mVideo->isPaused())
                    node->mVideo->pause();
                if (node->mWidget && node->mScriptView)
                    node->mScriptView->update(std::nullopt);
            }
            return;
        }
        const auto size = root.mViewport;
        if (!mView)
        {
            static constexpr std::array layers{ "LuaV2UI", "LoadingScreen", "LuaV2Overlay" };
            mView = MyGUI::Gui::getInstance().createWidget<MyGUI::Widget>("",
                MyGUI::IntCoord(0, 0, size.width, size.height), MyGUI::Align::Default,
                layers[static_cast<size_t>(layer)]);
            root.mWidget = mView;
            registerWidget(root);
        }
        // Layer picking excludes pointer hits. Disable the root as well so
        // descendants cannot acquire keyboard or controller focus.
        updatePicking(root, mModalRoot, layer != UiLayer::PassiveOverlay);
        mView->setSize(size);
        mView->setVisible(true);
        updateWidgets(root);
        // MyGUI appends replacement textures to its draw batches. Restore sibling order.
        if (std::exchange(mTextureChanged, false))
            mView->_updateChilds(false);
    }

    void MyGuiRenderer::createWidget(WidgetNode& node, MyGUI::Widget& widget, const MyGUI::IntCoord& coord)
    {
        if (node.mKind == WidgetKind::TextLabel)
            node.mWidget = widget.createWidget<MyGUI::TextBox>("LuaText", coord, MyGUI::Align::Default);
        else if (node.mKind == WidgetKind::TextBox)
        {
            // Application-only profiles load the core Luau skins without native window assets.
            const bool native = MyGUI::SkinManager::getInstance().isExist("MW_TextEdit");
            auto* editor = widget.createWidget<MyGUI::EditBox>(
                native ? "MW_TextEdit" : "LuaTextEdit", coord, MyGUI::Align::Default);
            if (!native)
                editor->setFontName(getUiFont(node.mFont).getResourceName());
            editor->eventEditTextChange += MyGUI::newDelegate(&node, &WidgetNode::textChanged);
            editor->eventEditSelectAccept += MyGUI::newDelegate(&node, &WidgetNode::textSubmitted);
            node.mWidget = editor;
        }
        else if (node.mScriptView)
        {
            auto* view = widget.createWidget<MyGUI::ScrollView>("MW_ScrollViewVH", coord, MyGUI::Align::Default);
            view->setCanvasAlign(MyGUI::Align::Left | MyGUI::Align::Top);
            node.mScriptView->attachTo(*view);
            node.mWidget = view;
        }
        else if (node.mKind == WidgetKind::ImageLabel)
            node.mWidget = widget.createWidget<MyGUI::ImageBox>("ImageBox", coord, MyGUI::Align::Default);
        else
            node.mWidget = widget.createWidget<MyGUI::Widget>(
                node.mOverlay ? MyGUI::WidgetStyle::Overlapped : MyGUI::WidgetStyle::Child, "", coord,
                MyGUI::Align::Default);
        if (node.mKind == WidgetKind::VideoFrame)
        {
            node.mVideo
                = node.mWidget->createWidget<MWGui::VideoWidget>("ImageBox", MyGUI::IntCoord(), MyGUI::Align::Default);
            node.mVideo->setNeedMouseFocus(false);
            node.mVideo->setNeedKeyFocus(false);
            node.mVideo->setVFS(mVfs);
            node.mSourceChanged = true;
        }
        else if (node.mKind == WidgetKind::ImageLabel)
            node.mSourceChanged = true;
        registerWidget(node);
        node.mRenderedParent = node.mParent;
        node.mDirty = true;
    }

    void MyGuiRenderer::startVideo(WidgetNode& node)
    {
        node.mVideo->stop();
        if (node.mSource.empty())
        {
            node.mPlaybackState = "Stopped";
            return;
        }
        if (mVfs->exists(VFS::Path::Normalized(node.mSource)))
        {
            node.mVideo->playVideo(node.mSource);
            if (node.mVideo->getVideoWidth() > 0)
            {
                node.mPlaybackState = "Playing";
                mTextureChanged = true;
                Log(Debug::Verbose) << "Lua API v2 UI video: " << node.mSource;
                return;
            }
        }
        node.mPlaybackState = "Failed";
        Log(Debug::Warning) << "Lua API v2 UI could not play video: " << node.mSource;
    }

    void MyGuiRenderer::updateImage(WidgetNode& node, const MyGUI::IntCoord& coord, bool resized)
    {
        const auto& live = node.mImage.mLive;
        if (live && node.mWidget->getInheritedVisible() && coord.width > 0 && coord.height > 0)
            live->prepare();
        const auto& image = live ? live->mTexture : node.mImage.mTexture;
        const bool textureChanged = std::exchange(node.mSourceChanged, false) || image != node.mDisplayedImage;
        if (textureChanged)
        {
            auto* source = static_cast<MyGUIPlatform::GuiTexture*>(image.get());
            if (!source && !node.mSource.empty())
                source = static_cast<MyGUIPlatform::GuiTexture*>(
                    MyGUI::RenderManager::getInstance().getTexture(node.mSource));
            auto* texture = source;
            std::unique_ptr<MyGUIPlatform::GuiTexture> imageOverride;
            const bool tile = !live && (node.mTileHorizontal || node.mTileVertical);
            if (source && source->getWidth() > 0 && source->getHeight() > 0 && (tile || node.mAdditive))
            {
                // Keep sampler and blend changes local to this image, even when its source is shared.
                imageOverride = source->withSettings(
                    { tile && node.mTileHorizontal, tile && node.mTileVertical }, node.mAdditive);
                texture = imageOverride.get();
            }
            node.mWidget->setRenderItemTexture(texture);
            node.mImageOverride = std::move(imageOverride);
            node.mDisplayedImage = image;
            mTextureChanged = true;
        }
        const bool uvChanged = std::exchange(node.mUVChanged, false);
        if (textureChanged || uvChanged || (resized && node.mImageOverride))
        {
            float u = 1.f;
            float v = 1.f;
            if (!live && node.mImageOverride && node.mTileHorizontal)
                u = static_cast<float>(coord.width) / node.mImageOverride->getWidth();
            if (!live && node.mImageOverride && node.mTileVertical)
                v = static_cast<float>(coord.height) / node.mImageOverride->getHeight();
            const float left = static_cast<float>(node.mUVOffset.x);
            const float top = static_cast<float>(node.mUVOffset.y);
            const float right = left + u * static_cast<float>(node.mUVSize.x);
            const float bottom = top + v * static_cast<float>(node.mUVSize.y);
            node.mWidget->getSubWidgetMain()->_setUVSet(node.mImage.mFlipY
                    ? MyGUI::FloatRect(left, 1.f - top, right, 1.f - bottom)
                    : MyGUI::FloatRect(left, top, right, bottom));
        }
    }

    void MyGuiRenderer::updateVideo(WidgetNode& node)
    {
        if (std::exchange(node.mSourceChanged, false))
            startVideo(node);
        if (node.mPlaybackState != "Playing")
            return;
        if (node.mVideo->update())
            node.mVideo->commitFrame();
        else if (node.mLooped)
            startVideo(node);
        else
        {
            node.mVideo->stop();
            node.mPlaybackState = "Ended";
        }
        if (node.mPlaybackState == "Playing")
            node.mVideo->autoResize(node.mStretchVideo);
    }

    void MyGuiRenderer::updateWidgets(WidgetNode& parent)
    {
        const auto size = parent.mWidget->getSize();
        const auto layout = parent.layoutChildren({ size.width, size.height });
        std::size_t visibleIndex = 0;
        for (WidgetNode* child : parent.mChildren)
        {
            WidgetNode& node = *child;
            const auto bounds = layout.bounds(node, visibleIndex);
            if (node.mVisible)
                ++visibleIndex;
            const MyGUI::IntCoord coord(bounds.mLeft, bounds.mTop, bounds.mWidth, bounds.mHeight);
            if (!node.mWidget)
                createWidget(node, *parent.mWidget, coord);
            else if (node.mRenderedParent != &parent)
            {
                node.mWidget->attachToWidget(parent.mWidget,
                    node.mOverlay ? MyGUI::WidgetStyle::Overlapped : MyGUI::WidgetStyle::Child);
                node.mRenderedParent = &parent;
                node.mDirty = true;
            }
            updatePicking(node, mModalRoot);
            const bool resized = node.mWidget->getSize() != coord.size();
            if (node.mWidget->getCoord() != coord)
                node.mWidget->setCoord(coord);
            if (node.mDirty || (resized && node.mKind == WidgetKind::TextLabel))
            {
                applyStyle(node);
                node.mDirty = false;
            }
            if (node.mKind == WidgetKind::ImageLabel)
                updateImage(node, coord, resized);
            if (node.mVideo)
            {
                if (MWBase::Environment::get().getWindowManager()->isWindowVisible())
                {
                    if (node.mVideo->isPaused() && node.mPlaybackState == "Playing")
                        node.mVideo->resume();
                    updateVideo(node);
                }
                else if (node.mPlaybackState == "Playing" && !node.mVideo->isPaused())
                    node.mVideo->pause();
                node.mVideo->setVisible(node.mPlaybackState == "Playing");
            }
            if (std::exchange(node.mRaiseRequested, false) && node.mOverlay)
            {
                // Match mouse activation for touch, keyboard and controller navigation.
                auto* layer = node.mWidget->getLayerNode();
                if (layer && layer->getParent())
                    layer->getParent()->upChildItemNode(layer);
                parent.mWidget->_forcePick(node.mWidget);
            }
            if (std::exchange(node.mFocusRequested, false) && node.mWidget->getNeedKeyFocus()
                && node.mWidget->getInheritedVisible() && node.mWidget->getInheritedEnabled())
                MWBase::Environment::get().getWindowManager()->setKeyFocusWidget(node.mWidget);
            if (node.mScriptView)
                node.mScriptView->update(node.mWidget->getInheritedVisible() ? node.mScriptPage : std::nullopt);
            updateWidgets(node);
        }
    }

}
