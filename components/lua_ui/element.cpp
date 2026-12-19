#include "element.hpp"

#include <MyGUI_Gui.h>

#include "components/settings/values.hpp"
#include "adapter.hpp"
#include "content.hpp"
#include "util.hpp"
#include "widget.hpp"

namespace LuaUi
{
    namespace
    {
        using namespace LuaUtil::Binding;

        namespace LayoutKeys
        {
            constexpr std::string_view type = "type";
            constexpr std::string_view name = "name";
            constexpr std::string_view layer = "layer";
            constexpr std::string_view templateLayout = "template";
            constexpr std::string_view props = "props";
            constexpr std::string_view events = "events";
            constexpr std::string_view content = "content";
            constexpr std::string_view external = "external";
            constexpr std::string_view userData = "userData";

            const std::vector<std::string_view> allKeys
                = { type, name, layer, templateLayout, props, events, content, external, userData };
        }

        const std::string defaultWidgetType = "LuaWidget";

        constexpr uint64_t maxDepth = 250;

        std::string readString(lua_State* lua, int layout, std::string_view key, std::string_view fallback = {})
        {
            StackGuard stack(lua);
            pushField(lua, layout, key);
            return lua_type(lua, -1) == LUA_TSTRING ? std::string(checkString(lua, -1)) : std::string(fallback);
        }

        RegistryRef referenceField(lua_State* lua, int layout, std::string_view key)
        {
            StackGuard stack(lua);
            pushField(lua, layout, key);
            return RegistryRef(lua, -1);
        }

        std::string widgetType(lua_State* lua, int layout)
        {
            StackGuard stack(lua);
            pushField(lua, layout, LayoutKeys::type);
            const bool hasType = !lua_isnil(lua, -1);
            std::string type = readValue<std::string>(lua, -1).value_or(defaultWidgetType);
            pushField(lua, layout, LayoutKeys::templateLayout);
            pushField(lua, -1, LayoutKeys::type);
            if (!lua_isnil(lua, -1))
            {
                std::string templateType = readValue<std::string>(lua, -1).value_or(defaultWidgetType);
                if (hasType && templateType != type)
                    throw std::logic_error(
                        "Template layout type " + type + " doesn't match template type " + templateType);
                type = std::move(templateType);
            }
            return type;
        }

        void destroyWidget(WidgetExtension* ext)
        {
            ext->deinitialize();
            MyGUI::Gui::getInstancePtr()->destroyWidget(ext->widget());
        }

        void detachElements(WidgetExtension* ext)
        {
            auto predicate = [](WidgetExtension* child) {
                if (child->isRoot())
                    return true;
                detachElements(child);
                return false;
            };
            ext->detachChildrenIf(predicate);
            ext->detachTemplateChildrenIf(predicate);
        }

        void destroyChild(WidgetExtension* ext)
        {
            if (!ext->isRoot())
            {
                detachElements(ext);
                destroyWidget(ext);
            }
            else
                ext->detachFromParent();
        }

        void destroyRoot(WidgetExtension* ext)
        {
            detachElements(ext);
            destroyWidget(ext);
        }

        void updateRootCoord(WidgetExtension* ext)
        {
            WidgetExtension* root = ext;
            while (root->getParent())
                root = root->getParent();
            root->updateCoord();
        }

        WidgetExtension* pluckElementRoot(const std::shared_ptr<Element>& element, uint64_t depth)
        {
            if (element->mState == Element::Destroyed || element->mState == Element::Destroy)
                throw std::logic_error("Using a destroyed element as a layout child");
            // The child can have a pending create action from this frame.
            if (element->mState == Element::New)
                element->create(depth + 1);
            assert(element->mRoot);
            return element->mRoot;
        }

        WidgetExtension* createWidget(
            lua_State* lua, int layout, bool isRoot, uint64_t depth, bool menu, ResourceManager* resources);
        void updateWidget(WidgetExtension* ext, lua_State* lua, int layout, uint64_t depth);

        std::vector<WidgetExtension*> updateContent(const std::vector<WidgetExtension*>& children, lua_State* lua,
            int contentIndex, uint64_t depth, bool menu, ResourceManager* resources)
        {
            ++depth;
            if (lua_isnil(lua, contentIndex))
            {
                for (WidgetExtension* child : children)
                    destroyChild(child);
                return {};
            }
            const ContentView content(lua, contentIndex);
            const size_t size = content.size(lua);
            std::vector<WidgetExtension*> result(size);
            const size_t existingSize = std::min(children.size(), size);
            std::vector<WidgetExtension*> toDestroy;
            for (size_t i = 0; i < size; ++i)
            {
                StackGuard stack(lua);
                content.pushAt(lua, i);
                const int child = lua_gettop(lua);
                WidgetExtension* ext = i < existingSize ? children[i] : nullptr;
                if (auto element = readElement(lua, child))
                    result[i] = pluckElementRoot(element, depth);
                else if (ext && ext->widget()->getTypeName() == widgetType(lua, child))
                {
                    updateWidget(ext, lua, child, depth);
                    result[i] = ext;
                }
                else
                    result[i] = createWidget(lua, child, false, depth, menu, resources);
                if (ext && ext != result[i])
                    toDestroy.push_back(ext);
            }
            // Let the new widgets initialize before removing the old ones.
            for (size_t i = existingSize; i < children.size(); ++i)
                destroyChild(children[i]);
            for (WidgetExtension* ext : toDestroy)
                destroyChild(ext);
            return result;
        }

        void setTemplate(WidgetExtension* ext, lua_State* lua, int layout, uint64_t depth)
        {
            StackGuard stack(lua);
            ext->setTemplateProperties(referenceField(lua, layout, LayoutKeys::props));
            pushField(lua, layout, LayoutKeys::content);
            ext->setTemplateChildren(
                updateContent(ext->templateChildren(), lua, -1, depth + 1, ext->isMenu(), ext->resourceManager()));
        }

        void setEventCallbacks(WidgetExtension* ext, lua_State* lua, int events)
        {
            ext->clearCallbacks();
            if (lua_isnil(lua, events))
                return;
            if (!lua_istable(lua, events))
                throw std::logic_error("The \"events\" layout field must be a table of callbacks");
            events = absoluteIndex(lua, events);
            lua_pushnil(lua);
            while (lua_next(lua, events) != 0)
            {
                if (lua_type(lua, -2) != LUA_TSTRING)
                    Log(Debug::Warning) << "UI event key must be a string";
                else if (LuaUtil::Callback::isLuaCallback(lua, -1))
                    ext->setCallback(std::string(checkString(lua, -2)), LuaUtil::Callback::fromLua(lua, -1));
                else
                    Log(Debug::Warning) << "UI event handler for key \"" << checkString(lua, -2)
                                        << "\" must be an numidium.async.callback";
                lua_pop(lua, 1);
            }
        }

        WidgetExtension* createWidget(
            lua_State* lua, int layout, bool isRoot, uint64_t depth, bool menu, ResourceManager* resources)
        {
            if (!lua_istable(lua, layout))
                throw std::logic_error("A UI layout must be a table");
            static const auto widgetTypeMap = widgetTypeToName();
            std::string type = widgetType(lua, layout);
            if (!widgetTypeMap.contains(type))
                throw std::logic_error("Invalid widget type " + type);

            std::string name = readString(lua, layout, LayoutKeys::name);
            MyGUI::Widget* widget
                = MyGUI::Gui::getInstancePtr()->createWidgetT(type, {}, {}, MyGUI::Align::Default, {}, name);
            WidgetExtension* ext = dynamic_cast<WidgetExtension*>(widget);
            if (!ext)
                throw std::runtime_error("Invalid widget!");
            ext->initialize(lua, widget, isRoot, menu, resources);
            updateWidget(ext, lua, layout, depth);
            return ext;
        }

        void updateWidget(WidgetExtension* ext, lua_State* lua, int layout, uint64_t depth)
        {
            if (depth >= maxDepth)
                throw std::runtime_error("Maximum layout depth exceeded, probably caused by a circular reference");
            if (!lua_checkstack(lua, 16))
                throw std::runtime_error("Could not allocate Lua stack for the UI layout");
            if (!lua_istable(lua, layout))
                throw std::logic_error("A UI layout must be a table");
            StackGuard stack(lua);
            ext->reset();
            ext->setLayout(RegistryRef(lua, layout));
            ext->setExternal(referenceField(lua, layout, LayoutKeys::external));
            pushField(lua, layout, LayoutKeys::templateLayout);
            setTemplate(ext, lua, -1, depth);
            lua_pop(lua, 1);
            ext->setProperties(referenceField(lua, layout, LayoutKeys::props));
            pushField(lua, layout, LayoutKeys::events);
            setEventCallbacks(ext, lua, -1);
            lua_pop(lua, 1);
            pushField(lua, layout, LayoutKeys::content);
            ext->setChildren(updateContent(ext->children(), lua, -1, depth, ext->isMenu(), ext->resourceManager()));
            ext->updateCoord();
        }

        std::string setLayer(WidgetExtension* ext, lua_State* lua, int layout)
        {
            MyGUI::ILayer* layerNode = ext->widget()->getLayer();
            std::string_view currentLayer;
            if (layerNode)
                currentLayer = layerNode->getName();
            std::string newLayer = readString(lua, layout, LayoutKeys::layer);
            if (!newLayer.empty() && !MyGUI::LayerManager::getInstance().isExist(newLayer))
                throw std::logic_error(std::string("Layer ") + newLayer + " doesn't exist");
            else if (newLayer != currentLayer)
            {
                MyGUI::LayerManager::getInstance().attachToLayerNode(newLayer, ext->widget());
            }
            return newLayer;
        }
    }

    std::map<Element*, std::shared_ptr<Element>> Element::sMenuElements;
    std::map<Element*, std::shared_ptr<Element>> Element::sGameElements;

    std::shared_ptr<Element> readElement(lua_State* lua, int index)
    {
        return readResource<Element>(lua, index, elementType);
    }

    void pushElement(lua_State* lua, std::shared_ptr<Element> element)
    {
        if (element)
            pushUserdata(lua, elementType, std::move(element));
        else
            lua_pushnil(lua);
    }

    Element::Element(lua_State* lua, int layout, bool menu, int options, ResourceManager* resources)
        : mRoot(nullptr)
        , mLayout(lua, layout)
        , mState(New)
        , mMenu(menu)
        , mResources(resources)
    {
        if (options)
        {
            StackGuard stack(lua);
            pushField(lua, options, "noWarnUnused");
            mNoWarnUnused = readValue<bool>(lua, -1).value_or(false);
        }
    }

    std::shared_ptr<Element> Element::make(
        lua_State* lua, int layout, bool menu, int options, ResourceManager* resources)
    {
        if (!lua_istable(lua, layout))
            throw std::logic_error("A UI layout must be a table");
        if (options && !lua_isnoneornil(lua, options) && !lua_istable(lua, options))
            throw std::logic_error("UI element options must be a table");
        std::shared_ptr<Element> ptr(new Element(lua, layout, menu, options, resources));
        auto& container = menu ? sMenuElements : sGameElements;
        container[ptr.get()] = ptr;
        return ptr;
    }

    void Element::erase(Element* element)
    {
        element->destroy();
        sMenuElements.erase(element);
        sGameElements.erase(element);
    }

    const std::vector<std::string_view>& Element::allLayoutProperties()
    {
        return LayoutKeys::allKeys;
    }

    void Element::create(uint64_t depth)
    {
        if (mState != New)
            return;
        auto apply = [&](lua_State* lua) {
            mLayout.push(lua);
            const int layout = lua_gettop(lua);
            assert(!mRoot);
            mRoot = createWidget(lua, layout, true, depth, mMenu, mResources);
            mLayer = setLayer(mRoot, lua, layout);
            updateRootCoord(mRoot);
            WidgetExtension::refreshCursor();
            mState = Created;
            checkWarnings();
        };
        LuaUtil::Binding::protectedCall(
            mLayout.state(), [](lua_State* lua, void* data) { (*static_cast<decltype(apply)*>(data))(lua); }, &apply);
    }

    void Element::update()
    {
        if (mState != Update)
            return;
        auto apply = [&](lua_State* lua) {
            mLayout.push(lua);
            const int layout = lua_gettop(lua);
            assert(mRoot);
            if (mRoot->widget()->getTypeName() != widgetType(lua, layout))
            {
                // A root element can either be attached to another UI element or directly to a layer. Keep the
                // parent information before destroying the old widget: mRoot is no longer valid afterwards.
                WidgetExtension* oldRoot = mRoot;
                WidgetExtension* parent = oldRoot->getParent();
                if (parent == nullptr)
                {
                    destroyRoot(oldRoot);
                    try
                    {
                        mRoot = createWidget(lua, layout, true, 0, mMenu, mResources);
                    }
                    catch (...)
                    {
                        mRoot = nullptr;
                        mState = New;
                        throw;
                    }
                }
                else
                {
                    auto children = parent->children();
                    auto it = std::find(children.begin(), children.end(), oldRoot);
                    assert(it != children.end());

                    destroyRoot(oldRoot);
                    try
                    {
                        mRoot = createWidget(lua, layout, true, 0, mMenu, mResources);
                        *it = mRoot;
                    }
                    catch (...)
                    {
                        // Remove the old root from its parent's children even if we couldn't replace it.
                        children.erase(it);
                        parent->setChildren(children);
                        mRoot = nullptr;
                        mState = New;
                        throw;
                    }
                    parent->setChildren(children);
                }
            }
            else
            {
                updateWidget(mRoot, lua, layout, 0);
            }
            mLayer = setLayer(mRoot, lua, layout);
            updateRootCoord(mRoot);
            WidgetExtension::refreshCursor();
            mState = Created;
            checkWarnings();
        };
        LuaUtil::Binding::protectedCall(
            mLayout.state(), [](lua_State* lua, void* data) { (*static_cast<decltype(apply)*>(data))(lua); }, &apply);
    }

    void Element::destroy()
    {
        if (mState != Destroyed)
        {
            if (mAdapter)
                mAdapter->detach();
            if (mRoot != nullptr)
            {
                // If someone decided to destroy an element used as another element's content, we need to detach it
                // first so the parent doesn't end up holding a stale pointer
                if (WidgetExtension* parent = mRoot->getParent())
                    parent->detachChildrenIf([&](WidgetExtension* child) { return child == mRoot; });
                destroyRoot(mRoot);
                mRoot = nullptr;
            }
            mLayout = {};
        }
        mState = Destroyed;
    }

    void Element::checkWarnings()
    {
        if (mNoWarnUnused)
            // Currently unused warnings are our only warnings so we can just early out here.
            return;

        if (Settings::lua().mLuaDebug)
        {
            assert(mRoot);
            WidgetExtension::Warnings warnings;
            mRoot->collectWarnings(warnings, 0, true);
            for (const auto& warning : warnings)
                Log(Debug::Warning) << warning;
        }
        else if (!mWarnedOnce)
        {
            mWarnedOnce = true;
            WidgetExtension::Warnings dummy;
            if (mRoot->collectWarnings(dummy, 0, false))
            {
                Log(Debug::Warning) << "Warning generated while parsing layouts of a(n) " + mRoot->diagnosticName() + ". Set 'lua "
                                       "debug=true' in the [Lua] section of settings.cfg to enable detailed warnings.";
            }
        }
    }
}
