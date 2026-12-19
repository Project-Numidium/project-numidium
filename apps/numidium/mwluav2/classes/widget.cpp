#include "widget.hpp"

#include "services/fontservice.hpp"

#include <MyGUI_EditBox.h>
#include <MyGUI_RenderManager.h>
#include <components/myguiplatform/myguitexture.hpp>

namespace LuaV2
{
    WidgetNode::~WidgetNode() = default;

    WidgetNode::WidgetNode(WidgetKind kind)
        : mKind(kind)
    {
        if (kind == WidgetKind::Flex)
            mLayout.emplace<FlexLayout>();
        else if (kind == WidgetKind::Grid)
            mLayout.emplace<GridLayout>();
        else if (kind == WidgetKind::TextBox)
            mSelectable = true;
        else if (kind == WidgetKind::ScriptSettingsPage)
            mScriptView.emplace();
    }

    bool WidgetNode::picksInput() const
    {
        return mCursor || mSelectable || mScriptView
            || std::any_of(mSignals.begin(), mSignals.end(), [](const auto& entry) {
                   return entry.first <= WidgetSignal::InputCancelled && entry.second->connected();
               });
    }

    LayoutSize WidgetNode::naturalSize() const
    {
        if (mImage.mLive)
            return { mImage.size().width, mImage.size().height };
        if (!mNaturalSize)
        {
            if (mKind == WidgetKind::TextLabel || mKind == WidgetKind::TextBox)
                mNaturalSize = measureUiText(mText, mFont, mTextSize);
            else if (mImage.mTexture)
                mNaturalSize = mImage.mSize;
            else if (mKind == WidgetKind::ImageLabel && !mSource.empty())
                mNaturalSize = MyGUI::RenderManager::getInstance().getTextureSize(mSource);
            else
                mNaturalSize = MyGUI::IntSize{};
        }

        return { mNaturalSize->width, mNaturalSize->height };
    }

    void WidgetNode::invalidateTextSize()
    {
        mNaturalSize.reset();
        mWrappedText.reset();
        mPreviousWrap.reset();
    }

    const WidgetNode::WrappedText& WidgetNode::wrappedText(int width) const
    {
        // Flex and Grid can repeatedly measure at one width and render at another.
        if (mWrappedText && mWrappedText->fits(width))
            return *mWrappedText;
        if (mPreviousWrap && mPreviousWrap->fits(width))
            return *mPreviousWrap;

        auto caption = wrapUiText(mText, mFont, mTextSize, width);
        const auto size = measureUiText(caption, mFont, mTextSize);
        mPreviousWrap = std::move(mWrappedText);
        mWrappedText = std::make_unique<WrappedText>(width, std::move(caption), LayoutSize{ size.width, size.height });
        return *mWrappedText;
    }

    LayoutSize WidgetNode::wrappedSize(int width) const
    {
        return wrappedText(width).mSize;
    }

    MyGUI::IntCoord WidgetNode::absoluteCoord() const
    {
        if (mKind == WidgetKind::Root)
            return { 0, 0, mViewport.width, mViewport.height };

        MyGUI::IntCoord parent;
        ChildLayout layout;
        std::size_t visibleIndex = 0;
        if (mParent)
        {
            parent = mParent->absoluteCoord();
            layout = mParent->layoutChildren({ parent.width, parent.height });
            if (mVisible && !layout.mSlots.empty())
            {
                for (const auto* sibling : mParent->mChildren)
                {
                    if (sibling == this)
                        break;
                    if (sibling->mVisible)
                        ++visibleIndex;
                }
            }
        }
        const auto bounds = layout.bounds(*this, visibleIndex);
        return { parent.left + bounds.mLeft, parent.top + bounds.mTop, bounds.mWidth, bounds.mHeight };
    }

    void WidgetNode::queueInput(WidgetSignal kind, const InputEvent& event, std::optional<MyGUI::FloatPoint> point)
    {
        const auto found = mSignals.find(kind);
        if (mDestroyed || found == mSignals.end() || !found->second->connected())
            return;
        auto screen = mScreen.lock();
        if (!screen)
            return;
        std::optional<InputCoordinates> coordinates;
        if (point && mWidget)
        {
            const auto local = mWidget->layerToLocal(*point);
            coordinates = InputCoordinates{ point->left, point->top, local.left, local.top };
        }
        const auto name
            = kind <= WidgetSignal::InputEnded ? std::string_view{} : widgetSignalNames[static_cast<std::size_t>(kind)];
        screen->mPendingSignals.push_back({ found->second, WidgetEvent{ event, coordinates, name } });
    }

    void WidgetNode::queueSelection(WidgetSignal kind)
    {
        const auto found = mSignals.find(kind);
        if (mDestroyed || found == mSignals.end() || !found->second->connected())
            return;
        if (auto screen = mScreen.lock())
            screen->mPendingSignals.push_back({ found->second, {} });
    }

    void WidgetNode::selectionGained(MyGUI::Widget*, MyGUI::Widget*)
    {
        queueSelection(WidgetSignal::SelectionGained);
    }

    void WidgetNode::selectionLost(MyGUI::Widget*, MyGUI::Widget*)
    {
        queueSelection(WidgetSignal::SelectionLost);
    }

    void WidgetNode::textChanged(MyGUI::EditBox* editor)
    {
        const std::string text = editor->getOnlyText().asUTF8();
        if (mDestroyed || mText == text)
            return;
        mText = text;
        mNaturalSize.reset();
        queueText(WidgetSignal::TextChanged);
    }

    void WidgetNode::textSubmitted(MyGUI::EditBox* editor)
    {
        if (mDestroyed)
            return;
        textChanged(editor);
        queueText(WidgetSignal::Submitted);
    }

    void WidgetNode::queueText(WidgetSignal kind)
    {
        const auto listener = mSignals.find(kind);
        if (listener != mSignals.end() && listener->second->connected())
            if (auto screen = mScreen.lock())
                screen->mPendingSignals.push_back({ listener->second, mText });
    }

}
