#ifndef NUMIDIUM_LUAUI_WIDGET
#define NUMIDIUM_LUAUI_WIDGET

#include <functional>
#include <map>
#include <vector>

#include <MyGUI_Widget.h>

#include <components/debug/debuglog.hpp>
#include <components/lua/callback.hpp>

#include "padding.hpp"
#include "properties.hpp"

namespace LuaUi
{
    class ResourceManager;
    /*
     * extends MyGUI::Widget and its child classes
     * memory ownership is controlled by MyGUI
     * it is important not to call any WidgetExtension methods after destroying the MyGUI::Widget
     */
    class WidgetExtension
    {
    public:
        using Warnings = std::vector<std::string>;
        WidgetExtension();

        virtual ~WidgetExtension() = default;

        // must be called after creating the underlying MyGUI::Widget
        void initialize(lua_State* lua, MyGUI::Widget* self, bool isRoot, bool menu, ResourceManager* resources);
        // must be called after before destroying the underlying MyGUI::Widget
        virtual void deinitialize();

        MyGUI::Widget* widget() const { return mWidget; }

        bool isRoot() const { return mElementRoot; }
        bool isMenu() const { return mMenu; }
        ResourceManager* resourceManager() const { return mResources; }
        WidgetExtension* getParent() const { return mParent; }
        void detachFromParent();

        void detachChildrenIf(auto&& predicate) { detachChildrenIf(predicate, mChildren); }
        void detachTemplateChildrenIf(auto&& predicate) { detachChildrenIf(predicate, mTemplateChildren); }

        void reset();

        const std::vector<WidgetExtension*>& children() { return mChildren; }
        void setChildren(const std::vector<WidgetExtension*>&);

        const std::vector<WidgetExtension*>& templateChildren() { return mTemplateChildren; }
        void setTemplateChildren(const std::vector<WidgetExtension*>&);

        void setCallback(const std::string&, const LuaUtil::Callback&);
        void clearCallbacks();

        void setProperties(LuaUtil::Binding::RegistryRef props);
        void setTemplateProperties(LuaUtil::Binding::RegistryRef props) { mTemplateProperties = std::move(props); }

        void setExternal(LuaUtil::Binding::RegistryRef external) { mExternal = std::move(external); }

        MyGUI::IntCoord forcedCoord();
        void forceCoord(const MyGUI::IntCoord& offset);
        void forceSize(const MyGUI::IntSize& size);
        void forcePosition(const MyGUI::IntPoint& pos);
        void clearForced();

        virtual void updateCoord();
        void updateCursors();
        static void refreshCursor();

        void setLayout(LuaUtil::Binding::RegistryRef layout) { mLayout = std::move(layout); }

        template <typename T>
        T externalValue(std::string_view name, const T& defaultValue) const
        {
            return parseExternal(mExternal, name, defaultValue);
        }

        virtual MyGUI::IntSize calculateSize() const;
        virtual MyGUI::IntPoint calculatePosition(const MyGUI::IntSize& size) const;
        MyGUI::IntCoord calculateCoord() const;
        void mouseWheel(MyGUI::Widget*, float, float, float, float);

        virtual bool isTextInput() { return false; }
        bool collectWarnings(Warnings& warnings, int depth, bool generateWarningStrings) const;
        std::string diagnosticName() const;

    protected:
        virtual void initialize();
        void registerEvents(MyGUI::Widget* w);
        void clearEvents(MyGUI::Widget* w);

        void pushKeyEvent(lua_State* lua, MyGUI::KeyCode) const;
        void pushMouseEvent(
            lua_State* lua, int left, int top, MyGUI::MouseButton button = MyGUI::MouseButton::None) const;

        MyGUI::IntSize parentSize() const;
        // Size available for content, i.e., parent size minus padding
        MyGUI::IntSize getContentSize() const;
        // Offset of content area relative to widget position, i.e., where the content area starts
        MyGUI::IntPoint getContentOffset() const;
        MyGUI::Widget* contentWidget() const;
        virtual MyGUI::IntSize childScalingSize() const;
        virtual MyGUI::IntSize templateScalingSize() const;

        template <typename T>
        T propertyValue(std::string_view name, const T& defaultValue)
        {
            return parseProperty(mProperties, mTemplateProperties, name, defaultValue);
        }

        WidgetExtension* findDeepInTemplates(std::string_view flagName);
        std::vector<WidgetExtension*> findAllInTemplates(std::string_view flagName);

        virtual void updateTemplate();
        virtual void updateProperties();
        virtual void updateChildren() {}

        template <class Function>
        void protectedCall(Function function) const
        {
            if (mLua)
                LuaUtil::Binding::protectedCall(
                    mLua, [](lua_State* lua, void* data) { (*static_cast<Function*>(data))(lua); }, &function);
        }

        void triggerEvent(std::string_view name, lua_State* lua) const;
        template <class ArgFactory>
        void propagateEvent(std::string_view name, const ArgFactory& pushArgument) const
        {
            const WidgetExtension* widget = this;
            while (widget)
            {
                bool shouldPropagate = true;
                auto it = widget->mCallbacks.find(name);
                if (it != widget->mCallbacks.end())
                {
                    try
                    {
                        widget->protectedCall([&](lua_State* lua) {
                            pushArgument(lua, widget);
                            widget->mLayout.push(lua);
                            it->second.invoke(lua, 2);
                            shouldPropagate = lua_isboolean(lua, -1) && lua_toboolean(lua, -1);
                        });
                    }
                    catch (const std::exception& e)
                    {
                        Log(Debug::Warning) << name << " event propagation has failed: " << e.what();
                        shouldPropagate = false;
                    }
                }
                widget = widget->mPropagateEvents && shouldPropagate ? widget->mParent : nullptr;
            }
        }

        bool collectUnusedWarnings(std::vector<std::string>& warnings, bool generateWarningStrings) const;

        virtual const std::vector<std::string_view>& allUsedProperties() const;

        bool mForcePosition;
        bool mForceSize;
        // offsets the position and size, used only in C++ widget code
        MyGUI::IntCoord mForcedCoord;
        // position and size in pixels
        MyGUI::IntCoord mAbsoluteCoord;
        // position and size as a ratio of parent size
        MyGUI::FloatCoord mRelativeCoord;
        // negative position offset as a ratio of this widget's size
        // used in combination with relative coord to align the widget, e. g. center it
        MyGUI::FloatSize mAnchor;
        Padding mPadding;

        bool mPropagateEvents;
        bool mVisible; // used to implement updateVisible

    private:
        lua_State* mLua;
        MyGUI::Widget* mWidget;
        std::vector<WidgetExtension*> mChildren;
        std::vector<WidgetExtension*> mTemplateChildren;
        WidgetExtension* mSlot;
        std::map<std::string, LuaUtil::Callback, std::less<>> mCallbacks;
        LuaUtil::Binding::RegistryRef mLayout;
        LuaUtil::Binding::RegistryRef mProperties;
        LuaUtil::Binding::RegistryRef mTemplateProperties;
        LuaUtil::Binding::RegistryRef mExternal;
        WidgetExtension* mParent;
        bool mTemplateChild;
        bool mElementRoot;
        MyGUI::Widget* mContentWidget;
        std::string mCursor;
        bool mMenu = false;
        ResourceManager* mResources = nullptr;
        bool mHasCursor;

        void attach(WidgetExtension* ext);
        void attachTemplate(WidgetExtension* ext);
        bool setCursor(const std::string& cursor);
        void updateCursor();
        bool setInheritedCursor(const std::string& cursor);

        WidgetExtension* findDeep(std::string_view name);
        void findAll(std::string_view flagName, std::vector<WidgetExtension*>& result);

        void updateChildrenCoord();
        void parsePadding();

        void keyPress(MyGUI::Widget*, MyGUI::KeyCode, MyGUI::Char);
        void keyRelease(MyGUI::Widget*, MyGUI::KeyCode);
        void mouseMove(MyGUI::Widget*, int, int);
        void mouseDrag(MyGUI::Widget*, int, int, MyGUI::MouseButton);
        void mouseClick(MyGUI::Widget*);
        void mouseDoubleClick(MyGUI::Widget*);
        void mousePress(MyGUI::Widget*, int, int, MyGUI::MouseButton);
        void mouseRelease(MyGUI::Widget*, int, int, MyGUI::MouseButton);
        void focusGain(MyGUI::Widget*, MyGUI::Widget*);
        void focusLoss(MyGUI::Widget*, MyGUI::Widget*);

        void updateVisible();

        void detachChildrenIf(auto&& predicate, std::vector<WidgetExtension*>& children)
        {
            for (auto it = children.begin(); it != children.end();)
            {
                if (predicate(*it))
                {
                    (*it)->detachFromParent();
                    it = children.erase(it);
                }
                else
                    ++it;
            }
        }
    };

    class LuaWidget : public MyGUI::Widget, public WidgetExtension
    {
        MYGUI_RTTI_DERIVED(LuaWidget)
    };
}

#endif // !NUMIDIUM_LUAUI_WIDGET
