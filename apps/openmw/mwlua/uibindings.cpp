#include "uibindings.hpp"

#include <unordered_map>
#include <utility>
#include <vector>

#include <glm/vec2.hpp>

#include <components/lua/readonly.hpp>
#include <components/lua/sharedvalues.hpp>
#include <components/lua_ui/alignment.hpp>
#include <components/lua_ui/content.hpp>
#include <components/lua_ui/element.hpp>
#include <components/lua_ui/layers.hpp>
#include <components/lua_ui/registerscriptsettings.hpp>
#include <components/lua_ui/resources.hpp>
#include <components/lua_ui/util.hpp>

#include <components/misc/convert.hpp>
#include <components/misc/finitevalues.hpp>
#include <components/misc/strings/format.hpp>
#include <components/resource/resourcesystem.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/manager.hpp>

#include <cmath>
#include <numbers>

#include "context.hpp"
#include "luamanagerimp.hpp"

#include "../mwbase/environment.hpp"
#include "../mwbase/inputmanager.hpp"
#include "../mwbase/windowmanager.hpp"

#include <format>

namespace MWLua
{
    namespace
    {
        using namespace LuaUtil::Binding;
        constexpr int sMaxCursorSize = 128;

        const std::unordered_map<MWGui::GuiMode, std::string_view> modeToName{
            { MWGui::GM_Inventory, "Interface" },
            { MWGui::GM_Container, "Container" },
            { MWGui::GM_Companion, "Companion" },
            { MWGui::GM_MainMenu, "MainMenu" },
            { MWGui::GM_Journal, "Journal" },
            { MWGui::GM_Scroll, "Scroll" },
            { MWGui::GM_Book, "Book" },
            { MWGui::GM_Alchemy, "Alchemy" },
            { MWGui::GM_Repair, "Repair" },
            { MWGui::GM_Dialogue, "Dialogue" },
            { MWGui::GM_Barter, "Barter" },
            { MWGui::GM_Rest, "Rest" },
            { MWGui::GM_SpellBuying, "SpellBuying" },
            { MWGui::GM_Travel, "Travel" },
            { MWGui::GM_SpellCreation, "SpellCreation" },
            { MWGui::GM_Enchanting, "Enchanting" },
            { MWGui::GM_Recharge, "Recharge" },
            { MWGui::GM_Training, "Training" },
            { MWGui::GM_MerchantRepair, "MerchantRepair" },
            { MWGui::GM_Levelup, "LevelUp" },
            { MWGui::GM_Name, "ChargenName" },
            { MWGui::GM_Race, "ChargenRace" },
            { MWGui::GM_Birth, "ChargenBirth" },
            { MWGui::GM_Class, "ChargenClass" },
            { MWGui::GM_ClassGenerate, "ChargenClassGenerate" },
            { MWGui::GM_ClassPick, "ChargenClassPick" },
            { MWGui::GM_ClassCreate, "ChargenClassCreate" },
            { MWGui::GM_Review, "ChargenClassReview" },
            { MWGui::GM_Loading, "Loading" },
            { MWGui::GM_LoadingWallpaper, "LoadingWallpaper" },
            { MWGui::GM_Jail, "Jail" },
            { MWGui::GM_QuickKeysMenu, "QuickKeysMenu" },
        };

        const auto nameToMode = [] {
            std::unordered_map<std::string_view, MWGui::GuiMode> res;
            for (const auto& [mode, name] : modeToName)
                res[name] = mode;
            return res;
        }();

        constexpr char layerType[] = "OpenMW.Ui.Layer";

        template <bool After>
        int insertLayer(lua_State* lua)
        {
            using LuaUtil::Binding::checkString;
            auto& manager = *static_cast<LuaManager*>(lua_touserdata(lua, lua_upvalueindex(1)));
            std::string reference(checkString(lua, 1));
            std::string name(checkString(lua, 2));
            LuaUi::Layer::Options options{ true };
            if (lua_istable(lua, 3))
            {
                lua_getfield(lua, 3, "interactive");
                if (!lua_isnil(lua, -1))
                {
                    if (!lua_isboolean(lua, -1))
                        throw std::runtime_error("Layer option 'interactive' must be a boolean");
                    options.mInteractive = lua_toboolean(lua, -1);
                }
            }
            manager.addAction(
                [reference = std::move(reference), name = std::move(name), options] {
                    const std::size_t index = LuaUi::Layer::indexOf(reference);
                    if (index == LuaUi::Layer::count())
                        throw std::logic_error(std::format(
                            "Couldn't insert {} non-existent layer {}", After ? "after" : "before", reference));
                    LuaUi::Layer::insert(index + After, name, options);
                },
                After ? "Insert after UI layer" : "Insert before UI layer");
            return 0;
        }

        LuaUi::Layer& readLayer(lua_State* lua)
        {
            return *static_cast<LuaUi::Layer*>(luaL_checkudata(lua, 1, layerType));
        }

        int layerIterator(lua_State* lua)
        {
            const auto index = LuaUtil::Binding::checkNumber(lua, 2);
            if (index < 0 || std::trunc(index) != index || index >= static_cast<lua_Number>(LuaUi::Layer::count()))
            {
                lua_pushnil(lua);
                return 1;
            }
            lua_pushnumber(lua, index + 1);
            LuaUtil::Binding::pushUserdata(lua, layerType, LuaUi::Layer(static_cast<std::size_t>(index)));
            return 2;
        }

        int layerPairs(lua_State* lua)
        {
            LuaUtil::Binding::pushFunction<layerIterator>(lua);
            lua_pushvalue(lua, 1);
            lua_pushinteger(lua, 0);
            return 3;
        }

        void pushLayers(lua_State* lua, LuaManager& manager)
        {
            using namespace LuaUtil::Binding;
            if (luaL_newmetatable(lua, layerType))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& layer = readLayer(state);
                    pushString(state, std::format("UiLayer({})", layer.name()));
                    return 1;
                }>(lua, "__tostring");
                setFunction<+[](lua_State* state) -> int {
                    auto& layer = readLayer(state);
                    const auto key = checkString(state, 2);
                    if (key == "name")
                        pushString(state, layer.name());
                    else if (key == "size")
                        LuaUtil::pushMathValue(state, layer.size());
                    else
                        lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
            }
            lua_pop(lua, 1);

            lua_createtable(lua, 0, 3);
            setFunction<+[](lua_State* state) -> int {
                const auto index = LuaUi::Layer::indexOf(checkString(state, 1));
                if (index == LuaUi::Layer::count())
                    lua_pushnil(state);
                else
                    lua_pushnumber(state, static_cast<lua_Number>(index + 1));
                return 1;
            }>(lua, "indexOf");
            lua_pushlightuserdata(lua, &manager);
            setFunction<insertLayer<true>>(lua, "insertAfter", 1);
            lua_pushlightuserdata(lua, &manager);
            setFunction<insertLayer<false>>(lua, "insertBefore", 1);
            LuaUtil::wrapReadOnly(lua);
            lua_getmetatable(lua, -1);
            setFunction<+[](lua_State* state) -> int {
                lua_pushnumber(state, static_cast<lua_Number>(LuaUi::Layer::count()));
                return 1;
            }>(lua, "__len");
            lua_getfield(lua, -1, "t");
            setFunction<+[](lua_State* state) -> int {
                if (lua_type(state, 2) == LUA_TNUMBER)
                {
                    const auto index = lua_tonumber(state, 2);
                    if (index < 1 || std::trunc(index) != index
                        || index > static_cast<lua_Number>(LuaUi::Layer::count()))
                        throw std::logic_error("Invalid layer index");
                    pushUserdata(state, layerType, LuaUi::Layer(static_cast<std::size_t>(index) - 1));
                }
                else
                {
                    lua_pushvalue(state, 2);
                    lua_rawget(state, lua_upvalueindex(1));
                }
                return 1;
            }>(lua, "__index", 1);
            setFunction<layerPairs>(lua, "__pairs");
            setFunction<layerPairs>(lua, "__ipairs");
            lua_pop(lua, 1);
        }

        LuaManager& manager(lua_State* lua)
        {
            return *static_cast<LuaManager*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        bool isMenu(lua_State* lua)
        {
            return lua_toboolean(lua, lua_upvalueindex(2));
        }

        MWBase::WindowManager& windows()
        {
            return *MWBase::Environment::get().getWindowManager();
        }

        template <int (*Function)(lua_State*)>
        void uiFunction(lua_State* lua, const Context& context, const char* name)
        {
            lua_pushlightuserdata(lua, context.mLuaManager);
            lua_pushboolean(lua, context.mType == Context::Menu);
            setFunction<Function>(lua, name, 2);
        }

        template <class T>
        std::optional<T> readOption(lua_State* lua, const char* name)
        {
            StackGuard stack(lua);
            LuaUi::pushField(lua, 1, name);
            return LuaUi::readValue<T>(lua, -1);
        }

        void requireTable(lua_State* lua, int index)
        {
            if (!lua_istable(lua, index))
                throw std::runtime_error("Expected a table");
        }

        std::shared_ptr<LuaUi::Element> checkElement(lua_State* lua)
        {
            auto element = LuaUi::readElement(lua, 1);
            if (!element)
                throw std::runtime_error("Expected a UI Element");
            return element;
        }

        void registerElement(lua_State* lua, const Context& context)
        {
            if (luaL_newmetatable(lua, LuaUi::elementType))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto element = checkElement(state);
                    pushString(state, element->mLayer.empty() ? "UiElement" : "UiElement[" + element->mLayer + "]");
                    return 1;
                }>(lua, "__tostring");
                lua_createtable(lua, 0, 3);
                lua_createtable(lua, 0, 1);
                lua_pushliteral(lua, "LuaUi::Element");
                lua_setfield(lua, -2, "name");
                lua_setfield(lua, -2, "__type");
                uiFunction<+[](lua_State* state) -> int {
                    const auto element = checkElement(state);
                    if (element->mState == LuaUi::Element::Created)
                    {
                        manager(state).addAction([element] { element->update(); }, "Update UI");
                        element->mState = LuaUi::Element::Update;
                    }
                    return 0;
                }>(lua, context, "update");
                uiFunction<+[](lua_State* state) -> int {
                    const auto element = checkElement(state);
                    if (element->mState != LuaUi::Element::Destroyed)
                    {
                        manager(state).addAction([element] { LuaUi::Element::erase(element.get()); }, "Destroy UI");
                        element->mState = LuaUi::Element::Destroy;
                    }
                    return 0;
                }>(lua, context, "destroy");
                setFunction<+[](lua_State* state) -> int {
                    if (lua_type(state, 2) == LUA_TSTRING && checkString(state, 2) == "layout")
                        checkElement(state)->mLayout.push(state);
                    else
                    {
                        lua_pushvalue(state, 2);
                        lua_rawget(state, lua_upvalueindex(1));
                    }
                    return 1;
                }>(lua, "__index", 1);
                setFunction<+[](lua_State* state) -> int {
                    if (checkString(state, 2) != "layout")
                        throw std::runtime_error("Invalid UI Element property");
                    requireTable(state, 3);
                    checkElement(state)->mLayout = RegistryRef(state, 3);
                    return 0;
                }>(lua, "__newindex");
            }
            lua_pop(lua, 1);
        }

        void registerResources(lua_State* lua)
        {
            if (luaL_newmetatable(lua, LuaUi::textureType))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& texture = **static_cast<std::shared_ptr<LuaUi::TextureResource>*>(
                        luaL_checkudata(state, 1, LuaUi::textureType));
                    pushString(state, std::format("TextureResource[{}]", texture.mPath.value()));
                    return 1;
                }>(lua, "__tostring");
                setFunction<+[](lua_State* state) -> int {
                    const auto& texture = **static_cast<std::shared_ptr<LuaUi::TextureResource>*>(
                        luaL_checkudata(state, 1, LuaUi::textureType));
                    const auto key = checkString(state, 2);
                    if (key == "path")
                        pushString(state, texture.mPath.view());
                    else if (key == "offset")
                        LuaUtil::pushMathValue(state, texture.mOffset);
                    else if (key == "size")
                        LuaUtil::pushMathValue(state, texture.mSize);
                    else
                        lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
            }
            lua_pop(lua, 1);

            if (luaL_newmetatable(lua, LuaUi::cursorType))
            {
                setFunction<+[](lua_State* state) -> int {
                    const auto& cursor = **static_cast<std::shared_ptr<LuaUi::CursorResource>*>(
                        luaL_checkudata(state, 1, LuaUi::cursorType));
                    pushString(state, "CursorResource[" + cursor.mName + "]");
                    return 1;
                }>(lua, "__tostring");
                setFunction<+[](lua_State* state) -> int {
                    const auto left = LuaUi::readResource<LuaUi::CursorResource>(state, 1, LuaUi::cursorType);
                    const auto right = LuaUi::readResource<LuaUi::CursorResource>(state, 2, LuaUi::cursorType);
                    lua_pushboolean(state, left && right && *left == *right);
                    return 1;
                }>(lua, "__eq");
                setFunction<+[](lua_State* state) -> int {
                    const auto& cursor = **static_cast<std::shared_ptr<LuaUi::CursorResource>*>(
                        luaL_checkudata(state, 1, LuaUi::cursorType));
                    const auto key = checkString(state, 2);
                    if (key == "name")
                        pushString(state, cursor.mName);
                    else if (key == "path")
                        pushString(state, cursor.mPath.view());
                    else if (key == "size")
                        LuaUtil::pushMathValue(state, cursor.mSize);
                    else if (key == "hotspot")
                        LuaUtil::pushMathValue(state, cursor.mHotspot);
                    else if (key == "rotation")
                        lua_pushnumber(state, cursor.mRotation);
                    else
                        lua_pushnil(state);
                    return 1;
                }>(lua, "__index");
            }
            lua_pop(lua, 1);
        }

        int getElements(lua_State* state)
        {
            const bool menu = isMenu(state);
            const auto layer = lua_isnoneornil(state, 1) ? std::nullopt : std::optional(checkString(state, 1));
            lua_newtable(state);
            std::unordered_map<MyGUI::ILayerNode*, std::vector<std::shared_ptr<LuaUi::Element>>> elementsByLayerNode;
            LuaUi::Element::forEachShared(menu, [&](const std::shared_ptr<LuaUi::Element>& element) {
                if ((element->mState != LuaUi::Element::Created && element->mState != LuaUi::Element::Update)
                    || element->mRoot == nullptr)
                    return;

                MyGUI::ILayer* elementLayer = nullptr;
                MyGUI::ILayerNode* layerNode = nullptr;
                for (LuaUi::WidgetExtension* ext = element->mRoot; ext != nullptr && elementLayer == nullptr;
                    ext = ext->getParent())
                {
                    elementLayer = ext->widget()->getLayer();
                    layerNode = ext->widget()->getLayerNode();
                }

                if (!elementLayer)
                    return;

                if (layer && elementLayer->getName() != *layer)
                    return;

                elementsByLayerNode[layerNode].push_back(element);
            });

            size_t index = 1;
            const auto appendLayer = [&](MyGUI::ILayer* currentLayer) {
                for (size_t nodeIndex = 0; nodeIndex < currentLayer->getLayerNodeCount(); ++nodeIndex)
                {
                    const auto it = elementsByLayerNode.find(currentLayer->getLayerNodeAt(nodeIndex));
                    if (it == elementsByLayerNode.end())
                        continue;
                    for (std::shared_ptr<LuaUi::Element>& element : it->second)
                    {
                        LuaUi::pushElement(state, std::move(element));
                        lua_rawseti(state, -2, static_cast<int>(index++));
                    }
                    elementsByLayerNode.erase(it);
                }
            };

            MyGUI::LayerManager& layerManager = MyGUI::LayerManager::getInstance();
            for (size_t layerIndex = 0; layerIndex < layerManager.getLayerCount(); ++layerIndex)
            {
                MyGUI::ILayer* currentLayer = layerManager.getLayer(layerIndex);
                if (!layer || currentLayer->getName() == *layer)
                    appendLayer(currentLayer);
            }

            // A layer node may be absent or disappear between a UI update and this query. Preserve these Elements
            // rather than omitting them, but their render order is no longer available
            for (auto& [_, elements] : elementsByLayerNode)
                for (std::shared_ptr<LuaUi::Element>& element : elements)
                {
                    LuaUi::pushElement(state, std::move(element));
                    lua_rawseti(state, -2, static_cast<int>(index++));
                }

            return 1;
        }

        int registerCursor(lua_State* state)
        {
            requireTable(state, 1);
            LuaUi::CursorData data;
            data.mName = readOption<std::string>(state, "name").value_or("");
            data.mPath = VFS::Path::Normalized(readOption<std::string>(state, "path").value_or(""));
            if (data.mPath.empty())
                throw std::logic_error("Invalid cursor path");
            if (!MWBase::Environment::get().getResourceSystem()->getVFS()->exists(data.mPath))
                throw std::logic_error("Cursor texture does not exist: " + std::string(data.mPath));
            const auto size = readOption<glm::vec2>(state, "size");
            const auto hotspot = readOption<glm::vec2>(state, "hotspot");
            if (!size || !hotspot)
                throw std::logic_error("Cursor size and hotspot must be vectors");
            data.mSize = *size;
            data.mHotspot = *hotspot;
            data.mPersistent = isMenu(state);
            if (const auto rotation = readOption<double>(state, "rotation"))
            {
                constexpr double fullTurn = 2 * std::numbers::pi;
                data.mRotation = std::fmod(static_cast<double>(Misc::FiniteDouble(*rotation)), fullTurn);
                if (data.mRotation < 0)
                    data.mRotation += fullTurn;
            }

            auto integral = [](float value) { return std::isfinite(value) && std::floor(value) == value; };
            if (!integral(data.mSize.x) || !integral(data.mSize.y) || !integral(data.mHotspot.x)
                || !integral(data.mHotspot.y) || data.mSize.x <= 0 || data.mSize.y <= 0 || data.mHotspot.x < 0
                || data.mHotspot.y < 0 || data.mHotspot.x >= data.mSize.x || data.mHotspot.y >= data.mSize.y)
                throw std::logic_error("Invalid cursor size or hotspot");
            if (data.mSize.x > sMaxCursorSize || data.mSize.y > sMaxCursorSize)
                throw std::logic_error("Cursor size cannot exceed 128 pixels");

            auto cursor = manager(state).uiResourceManager()->registerCursor(std::move(data));
            manager(state).addAction([cursor] {
                MWBase::Environment::get().getWindowManager()->createLuaCursor(cursor->resourceName(),
                    std::string(cursor->mPath), static_cast<int>(cursor->mSize.x), static_cast<int>(cursor->mSize.y),
                    static_cast<int>(cursor->mHotspot.x), static_cast<int>(cursor->mHotspot.y),
                    -cursor->mRotation * 180.0 / std::numbers::pi);
                auto updateCursors = [](LuaUi::Element* element) {
                    if (element->mRoot)
                        element->mRoot->updateCursors();
                };
                LuaUi::Element::forEach(true, updateCursors);
                LuaUi::Element::forEach(false, updateCursors);
                LuaUi::WidgetExtension::refreshCursor();
            });

            pushUserdata(state, LuaUi::cursorType, std::move(cursor));
            return 1;
        }

        int setUiModes(lua_State* lua)
        {
            requireTable(lua, 1);
            std::vector<MWGui::GuiMode> newStack(lua_objlen(lua, 1));
            for (size_t i = 0; i < newStack.size(); ++i)
            {
                lua_pushinteger(lua, static_cast<int>(i + 1));
                lua_gettable(lua, 1);
                newStack[i] = nameToMode.at(checkString(lua, -1));
                lua_pop(lua, 1);
            }
            std::optional<LObject> arg;
            if (!lua_isnoneornil(lua, 2))
            {
                if (const auto* object = readObjectOrCell<LObject>(lua, 2))
                    arg = *object;
                else
                    throw std::runtime_error("Game object expected");
            }
            manager(lua).addAction(
                [newStack = std::move(newStack), arg = std::move(arg)] {
                    auto& windowManager = windows();
                    const MWWorld::Ptr ptr = arg ? arg->ptr() : MWWorld::Ptr{};
                    const auto& stack = windowManager.getGuiModeStack();
                    size_t common = 0;
                    while (common < std::min(stack.size(), newStack.size()) && stack[common] == newStack[common])
                        ++common;
                    for (size_t i = stack.size() - common; i > 0; --i)
                        windowManager.popGuiMode(true);
                    if (common == newStack.size() && !newStack.empty() && arg)
                        windowManager.pushGuiMode(newStack.back(), ptr);
                    for (size_t i = common; i < newStack.size(); ++i)
                        windowManager.pushGuiMode(newStack[i], ptr);
                },
                "Set UI modes");
            return 0;
        }

        void pushNameSet(lua_State* lua, const auto& names)
        {
            lua_newtable(lua);
            for (std::string_view name : names)
            {
                pushString(lua, name);
                lua_pushvalue(lua, -1);
                lua_rawset(lua, -3);
            }
        }

        void pushUiApi(lua_State* lua, const Context& context)
        {
            lua_newtable(lua);
            lua_newtable(lua);
            const auto setEnum = [lua](const char* name, auto value) {
                lua_pushinteger(lua, static_cast<int>(value));
                lua_setfield(lua, -2, name);
            };
            setEnum("CONFINED", MWBase::CursorMode::Confined);
            setEnum("FREE", MWBase::CursorMode::Free);
            setEnum("LOCKED", MWBase::CursorMode::Locked);
            LuaUtil::wrapReadOnly(lua, true);
            lua_setfield(lua, -2, "CursorMode");

            uiFunction<+[](lua_State* state) -> int {
                const auto mode = static_cast<MWBase::CursorMode>(checkInteger(state, 1));
                manager(state).addAction([mode] { MWBase::Environment::get().getInputManager()->setCursorMode(mode); });
                return 0;
            }>(lua, context, "setCursorMode");
            setFunction<+[](lua_State* state) -> int {
                lua_pushinteger(state, static_cast<int>(MWBase::Environment::get().getInputManager()->getCursorMode()));
                return 1;
            }>(lua, "getCursorMode");
            uiFunction<+[](lua_State* state) -> int {
                const auto value = LuaUtil::readMathValue<glm::vec2>(state, 1);
                if (!value)
                    throw std::runtime_error("Expected a cursor position vector");
                const auto position = Misc::Convert::toOsg(glm::vec2(Misc::FiniteVec2f(*value)));
                manager(state).addAction(
                    [position] { MWBase::Environment::get().getInputManager()->setCursorPosition(position); });
                return 0;
            }>(lua, context, "setCursorPosition");
            setFunction<+[](lua_State* state) -> int {
                LuaUtil::pushMathValue(
                    state, Misc::Convert::toGlm(MWBase::Environment::get().getInputManager()->getCursorPosition()));
                return 1;
            }>(lua, "getCursorPosition");
            uiFunction<+[](lua_State* state) -> int {
                const bool visible = checkBoolean(state, 1);
                manager(state).addAction([visible] { windows().setCursorVisible(visible); });
                return 0;
            }>(lua, context, "setCursorVisible");
            setFunction<+[](lua_State* state) -> int {
                lua_pushboolean(state, windows().getCursorVisible());
                return 1;
            }>(lua, "getCursorVisible");
            uiFunction<+[](lua_State* state) -> int {
                const bool visible = checkBoolean(state, 1);
                manager(state).addAction([visible] { windows().setHudVisibility(visible); });
                return 0;
            }>(lua, context, "_setHudVisibility");
            setFunction<+[](lua_State* state) -> int {
                lua_pushboolean(state, windows().isHudVisible());
                return 1;
            }>(lua, "_isHudVisible");
            setFunction<+[](lua_State* state) -> int {
                lua_pushinteger(state, Settings::gui().mFontSize);
                return 1;
            }>(lua, "_getDefaultFontSize");
            uiFunction<+[](lua_State* state) -> int {
                const auto message = checkString(state, 1);
                auto mode = MWGui::ShowInDialogueMode_IfPossible;
                if (!lua_isnoneornil(state, 2))
                {
                    requireTable(state, 2);
                    lua_getfield(state, 2, "showInDialogue");
                    if (!lua_isnil(state, -1))
                        mode = checkBoolean(state, -1) ? MWGui::ShowInDialogueMode_Only
                                                       : MWGui::ShowInDialogueMode_Never;
                }
                manager(state).addUIMessage(message, mode);
                return 0;
            }>(lua, context, "showMessage");
            setFunction<+[](lua_State* state) -> int {
                if (!lua_isnoneornil(state, 2))
                    requireTable(state, 2);
                windows().interactiveMessageBox(checkString(state, 1), { "#{Interface:OK}" });
                return 0;
            }>(lua, "_showInteractiveMessage");
            lua_newtable(lua);
            const auto setColor = [lua](const char* name, std::string_view value) {
                LuaUtil::pushMathValue(lua, Misc::Color::fromHex(value.substr(1)));
                lua_setfield(lua, -2, name);
            };
            setColor("Default", MWBase::WindowManager::sConsoleColor_Default);
            setColor("Error", MWBase::WindowManager::sConsoleColor_Error);
            setColor("Success", MWBase::WindowManager::sConsoleColor_Success);
            setColor("Info", MWBase::WindowManager::sConsoleColor_Info);
            LuaUtil::wrapReadOnly(lua, true);
            lua_setfield(lua, -2, "CONSOLE_COLOR");
            uiFunction<+[](lua_State* state) -> int {
                const auto color = LuaUtil::readMathValue<Misc::Color>(state, 2);
                if (!color)
                    throw std::runtime_error("Expected a console color");
                manager(state).addInGameConsoleMessage(std::format("{}\n", checkString(state, 1)), *color);
                return 0;
            }>(lua, context, "printToConsole");
            uiFunction<+[](lua_State* state) -> int {
                manager(state).addAction(
                    [mode = std::string(checkString(state, 1))] { windows().setConsoleMode(mode); });
                return 0;
            }>(lua, context, "setConsoleMode");
            setFunction<+[](lua_State* state) -> int {
                pushString(state, windows().getConsoleMode());
                return 1;
            }>(lua, "getConsoleMode");
            uiFunction<+[](lua_State* state) -> int {
                if (lua_isnil(state, 1))
                    manager(state).addAction([] { windows().setConsoleSelectedObject(MWWorld::Ptr()); });
                else if (const auto* object = readObjectOrCell<LObject>(state, 1))
                    manager(state).addAction([object = *object] { windows().setConsoleSelectedObject(object.ptr()); });
                else
                    throw std::runtime_error("Game object expected");
                return 0;
            }>(lua, context, "setConsoleSelectedObject");
            LuaUi::pushContentConstructor(*context.mLua);
            lua_setfield(lua, -2, "content");

            uiFunction<+[](lua_State* state) -> int {
                auto& apiManager = manager(state);
                auto element = LuaUi::Element::make(state, 1, isMenu(state), 2, apiManager.uiResourceManager());
                apiManager.addAction([element] { element->create(); }, "Create UI");
                LuaUi::pushElement(state, std::move(element));
                return 1;
            }>(lua, context, "create");
            uiFunction<getElements>(lua, context, "getElements");
            uiFunction<+[](lua_State* state) -> int {
                const bool menu = isMenu(state);
                LuaUi::Element::forEach(menu, [](LuaUi::Element* element) {
                    if (element->mState == LuaUi::Element::Created)
                        element->mState = LuaUi::Element::Update;
                });
                manager(state).addAction(
                    [menu] { LuaUi::Element::forEach(menu, [](LuaUi::Element* element) { element->update(); }); },
                    "Update all menu UI elements");
                return 0;
            }>(lua, context, "updateAll");
            setFunction<+[](lua_State* state) -> int {
                lua_pushnumber(state, Settings::gui().mMenuTransparency);
                return 1;
            }>(lua, "_getMenuTransparency");
            pushLayers(lua, *context.mLuaManager);
            lua_setfield(lua, -2, "layers");

            lua_newtable(lua);
            for (const auto& [type, name] : LuaUi::widgetTypeToName())
            {
                pushString(lua, type);
                lua_setfield(lua, -2, name.c_str());
            }
            LuaUtil::wrapReadOnly(lua, true);
            lua_setfield(lua, -2, "TYPE");
            lua_newtable(lua);
            setEnum("Start", LuaUi::Alignment::Start);
            setEnum("Center", LuaUi::Alignment::Center);
            setEnum("End", LuaUi::Alignment::End);
            LuaUtil::wrapReadOnly(lua, true);
            lua_setfield(lua, -2, "ALIGNMENT");
            setFunction<LuaUi::registerSettingsPage>(lua, "registerSettingsPage");
            setFunction<LuaUi::removeSettingsPage>(lua, "removeSettingsPage");
            uiFunction<+[](lua_State* state) -> int {
                requireTable(state, 1);
                LuaUi::TextureData data;
                data.mPath = VFS::Path::Normalized(readOption<std::string>(state, "path").value_or(""));
                if (data.mPath.empty())
                    throw std::logic_error("Invalid texture path");
                if (auto offset = readOption<glm::vec2>(state, "offset"))
                    data.mOffset = *offset;
                if (auto size = readOption<glm::vec2>(state, "size"))
                    data.mSize = *size;
                auto texture = manager(state).uiResourceManager()->registerTexture(std::move(data));
                pushUserdata(state, LuaUi::textureType, std::move(texture));
                return 1;
            }>(lua, context, "texture");
            uiFunction<registerCursor>(lua, context, "cursor");
            uiFunction<+[](lua_State* state) -> int {
                auto cursor = LuaUi::readResource<LuaUi::CursorResource>(state, 1, LuaUi::cursorType);
                if (!cursor && !lua_isnoneornil(state, 1))
                    throw std::runtime_error("Expected a cursor resource");
                manager(state).addAction([cursor = std::move(cursor)] {
                    windows().setLuaCursorOverride(cursor ? cursor->resourceName() : "");
                });
                return 0;
            }>(lua, context, "setCursor");
            uiFunction<+[](lua_State* state) -> int {
                auto cursor = manager(state).uiResourceManager()->findCursor(windows().getCurrentCursorName());
                if (cursor && (!isMenu(state) || cursor->mPersistent))
                    pushUserdata(state, LuaUi::cursorType, std::move(cursor));
                else
                    lua_pushnil(state);
                return 1;
            }>(lua, context, "getCursor");
            setFunction<+[](lua_State* state) -> int {
                LuaUtil::pushMathValue(state,
                    glm::vec2(static_cast<float>(Settings::video().mResolutionX),
                        static_cast<float>(Settings::video().mResolutionY)));
                return 1;
            }>(lua, "screenSize");
            setFunction<+[](lua_State* state) -> int {
                lua_newtable(state);
                for (const auto& [_, name] : modeToName)
                {
                    pushString(state, name);
                    lua_pushvalue(state, -1);
                    lua_rawset(state, -3);
                }
                return 1;
            }>(lua, "_getAllUiModes");
            setFunction<+[](lua_State* state) -> int {
                lua_newtable(state);
                int index = 1;
                for (auto mode : windows().getGuiModeStack())
                {
                    pushString(state, modeToName.at(mode));
                    lua_rawseti(state, -2, index++);
                }
                return 1;
            }>(lua, "_getUiModeStack");
            uiFunction<setUiModes>(lua, context, "_setUiModeStack");
            setFunction<+[](lua_State* state) -> int {
                pushNameSet(state, windows().getAllWindowIds());
                return 1;
            }>(lua, "_getAllWindowIds");
            setFunction<+[](lua_State* state) -> int {
                pushNameSet(state, windows().getAllowedWindowIds(nameToMode.at(checkString(state, 1))));
                return 1;
            }>(lua, "_getAllowedWindows");
            uiFunction<+[](lua_State* state) -> int {
                std::string window(checkString(state, 1));
                const bool disabled = checkBoolean(state, 2);
                manager(state).addAction(
                    [window = std::move(window), disabled] { windows().setDisabledByLua(window, disabled); });
                return 0;
            }>(lua, context, "_setWindowDisabled");
            setFunction<+[](lua_State* state) -> int {
                lua_pushboolean(state, windows().isWindowVisible(checkString(state, 1)));
                return 1;
            }>(lua, "_isWindowVisible");
            LuaUtil::wrapReadOnly(lua);
        }
    }

    void pushUserInterfacePackage(const Context& context)
    {
        lua_State* lua = context.mLua->unsafeState();
        constexpr char cache[] = "OpenMW.Ui.Packages";
        lua_getfield(lua, LUA_REGISTRYINDEX, cache);
        if (lua_isnil(lua, -1))
        {
            lua_pop(lua, 1);
            lua_newtable(lua);
            lua_pushvalue(lua, -1);
            lua_setfield(lua, LUA_REGISTRYINDEX, cache);
        }
        const int key = static_cast<int>(context.mType);
        lua_rawgeti(lua, -1, key);
        if (lua_isnil(lua, -1))
        {
            lua_pop(lua, 1);
            registerElement(lua, context);
            registerResources(lua);
            pushUiApi(lua, context);
            lua_pushvalue(lua, -1);
            lua_rawseti(lua, -3, key);
        }
        lua_remove(lua, -2);
    }
}
