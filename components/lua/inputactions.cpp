#include "inputactions.hpp"

#include <queue>
#include <set>

#include <components/debug/debuglog.hpp>

namespace LuaUtil
{
    namespace InputAction
    {
        namespace
        {
            std::string_view typeName(Type actionType)
            {
                switch (actionType)
                {
                    case Type::Boolean:
                        return "Boolean";
                    case Type::Number:
                        return "Number";
                    case Type::Range:
                        return "Range";
                    default:
                        throw std::logic_error("Unknown input action type");
                }
            }
        }

        MultiTree::Node MultiTree::insert()
        {
            size_t nextId = size();
            mChildren.push_back({});
            mParents.push_back({});
            return nextId;
        }

        bool MultiTree::validateTree() const
        {
            std::vector<bool> complete(size(), false);
            traverse([&complete](Node node) { complete[node] = true; });
            return std::find(complete.begin(), complete.end(), false) == complete.end();
        }

        template <typename Function>
        void MultiTree::traverse(Function callback) const
        {
            std::queue<Node> nodeQueue;
            std::vector<bool> complete(size(), false);
            for (Node root = 0; root < size(); ++root)
            {
                if (!complete[root])
                    nodeQueue.push(root);
                while (!nodeQueue.empty())
                {
                    Node node = nodeQueue.back();
                    nodeQueue.pop();

                    bool isComplete = true;
                    for (Node parent : mParents[node])
                        isComplete = isComplete && complete[parent];
                    complete[node] = isComplete;
                    if (isComplete)
                    {
                        callback(node);
                        for (Node child : mChildren[node])
                            nodeQueue.push(child);
                    }
                }
            }
        }

        bool MultiTree::multiEdge(Node target, const std::vector<Node>& source)
        {
            mParents[target].reserve(mParents[target].size() + source.size());
            for (Node s : source)
            {
                mParents[target].push_back(s);
                mChildren[s].push_back(target);
            }
            bool validTree = validateTree();
            if (!validTree)
            {
                for (Node s : source)
                {
                    mParents[target].pop_back();
                    mChildren[s].pop_back();
                }
            }
            return validTree;
        }

        Value captureValue(lua_State* lua, int index)
        {
            if (lua_isnoneornil(lua, index))
                return {};
            return std::make_shared<Binding::RegistryRef>(lua, index);
        }

        void pushValue(lua_State* lua, const Value& value)
        {
            if (value)
                value->push(lua);
            else
                lua_pushnil(lua);
        }

        namespace
        {
            bool validateActionValue(const Value& value, Type type)
            {
                if (!value)
                    return false;
                lua_State* lua = value->state();
                LuaUtil::Binding::StackGuard stack(lua);
                value->push(lua);
                switch (type)
                {
                    case Type::Boolean:
                        return lua_isboolean(lua, -1);
                    case Type::Number:
                        return lua_type(lua, -1) == LUA_TNUMBER;
                    case Type::Range:
                    {
                        if (lua_type(lua, -1) != LUA_TNUMBER)
                            return false;
                        const auto number = lua_tonumber(lua, -1);
                        return number >= 0 && number <= 1;
                    }
                }
                throw std::invalid_argument("Unknown action type");
            }

            std::string describe(const Value& value)
            {
                if (!value)
                    return "nil";
                lua_State* lua = value->state();
                LuaUtil::Binding::StackGuard stack(lua);
                value->push(lua);
                if (lua_isboolean(lua, -1))
                    return lua_toboolean(lua, -1) ? "true" : "false";
                if (const char* text = lua_tostring(lua, -1))
                    return text;
                return lua_typename(lua, lua_type(lua, -1));
            }

            bool equal(const Value& first, const Value& second)
            {
                if (!first || !second)
                    return first == second;
                lua_State* lua = first->state();
                LuaUtil::Binding::StackGuard stack(lua);
                first->push(lua);
                second->push(lua);
                return lua_equal(lua, -2, -1);
            }
        }

        void Registry::insert(const Info& info)
        {
            if (mIds.find(info.mKey) != mIds.end())
                throw std::domain_error("Action key \"" + info.mKey + "\" is already in use");
            if (info.mKey.empty())
                throw std::domain_error("Action key can't be an empty string");
            if (info.mL10n.empty())
                throw std::domain_error("Localization context can't be empty");
            if (!validateActionValue(info.mDefaultValue, info.mType))
                throw std::logic_error(
                    "Invalid value: \"" + describe(info.mDefaultValue) + "\" for action \"" + info.mKey + "\"");
            Id id = mBindingTree.insert();
            mKeys.push_back(info.mKey);
            mIds[std::string(info.mKey)] = id;
            mInfo.push_back(info);
            mHandlers.push_back({});
            mBindings.push_back({});
            mValues.push_back(info.mDefaultValue);
        }

        std::optional<std::string> Registry::nextKey(std::string_view key) const
        {
            auto it = mIds.find(key);
            if (it == mIds.end())
                return std::nullopt;
            auto nextId = it->second + 1;
            if (nextId >= mKeys.size())
                return std::nullopt;
            return mKeys.at(nextId);
        }

        std::optional<Info> Registry::operator[](std::string_view actionKey)
        {
            auto iter = mIds.find(actionKey);
            if (iter == mIds.end())
                return std::nullopt;
            return mInfo[iter->second];
        }

        Registry::Id Registry::safeIdByKey(std::string_view key)
        {
            auto iter = mIds.find(key);
            if (iter == mIds.end())
                throw std::logic_error("Unknown action key: \"" + std::string(key) + "\"");
            return iter->second;
        }

        bool Registry::bind(
            std::string_view key, const LuaUtil::Callback& callback, const std::vector<std::string_view>& dependencies)
        {
            Id id = safeIdByKey(key);
            std::vector<Id> dependencyIds;
            dependencyIds.reserve(dependencies.size());
            for (std::string_view s : dependencies)
                dependencyIds.push_back(safeIdByKey(s));
            bool validEdge = mBindingTree.multiEdge(id, dependencyIds);
            if (validEdge)
                mBindings[id].push_back(Binding{
                    callback,
                    std::move(dependencyIds),
                });
            return validEdge;
        }

        Value Registry::valueOfType(std::string_view key, Type type)
        {
            Id id = safeIdByKey(key);
            Info info = mInfo[id];
            if (info.mType != type)
            {
                std::string message("Attempt to get value of type \"");
                message += typeName(type);
                message += "\" from action \"";
                message += key;
                message += "\" with type \"";
                message += typeName(info.mType);
                message += "\"";
                throw std::logic_error(message);
            }
            return mValues[id];
        }

        void Registry::update(double dt)
        {
            mBindingTree.traverse([this, dt](Id node) {
                auto newValue = mValues[node];
                std::erase_if(mBindings[node], [&](const Binding& binding) {
                    if (!binding.mCallback.isValid())
                        return true;
                    lua_State* lua = binding.mCallback.state();
                    LuaUtil::Binding::StackGuard stack(lua);
                    try
                    {
                        if (!lua_checkstack(lua, static_cast<int>(binding.mDependencies.size()) + 8))
                            throw std::runtime_error("Could not allocate Lua stack for input action");
                        lua_pushnumber(lua, dt);
                        pushValue(lua, newValue);
                        for (Id parent : binding.mDependencies)
                            pushValue(lua, mValues[parent]);
                        binding.mCallback.invoke(lua, static_cast<int>(binding.mDependencies.size()) + 2);
                        newValue = captureValue(lua, -1);
                    }
                    catch (const std::exception& e)
                    {
                        if (!validateActionValue(newValue, mInfo[node].mType))
                            Log(Debug::Error) << "Error due to invalid value of action \"" << mKeys[node] << "\"(\""
                                              << describe(newValue) << "\"): " << e.what();
                        else
                            Log(Debug::Error) << "Error in callback: " << e.what();
                    }
                    return false;
                });

                if (!validateActionValue(newValue, mInfo[node].mType))
                    Log(Debug::Error) << "Invalid value of action \"" << mKeys[node] << "\": " << describe(newValue);
                if (equal(mValues[node], newValue))
                    return;
                mValues[node] = newValue;
                std::erase_if(mHandlers[node], [&](const Callback& handler) {
                    if (!handler.isValid())
                        return true;
                    lua_State* lua = handler.state();
                    LuaUtil::Binding::StackGuard stack(lua);
                    try
                    {
                        pushValue(lua, newValue);
                        handler.invoke(lua, 1);
                    }
                    catch (const std::exception& e)
                    {
                        Log(Debug::Error) << "Error in callback: " << e.what();
                    }
                    return false;
                });
            });
        }

        void Registry::clear(bool force)
        {
            std::vector<Info> infoToKeep;
            if (!force)
            {
                for (const Info& info : mInfo)
                    if (info.mPersistent)
                        infoToKeep.push_back(info);
            }
            mKeys.clear();
            mIds.clear();
            mInfo.clear();
            mHandlers.clear();
            mBindings.clear();
            mValues.clear();
            mBindingTree.clear();
            if (!force)
            {
                for (const Info& i : infoToKeep)
                    insert(i);
            }
        }
    }

    namespace InputTrigger
    {
        Registry::Id Registry::safeIdByKey(std::string_view key)
        {
            auto it = mIds.find(key);
            if (it == mIds.end())
                throw std::domain_error("Unknown trigger key \"" + std::string(key) + "\"");
            return it->second;
        }

        void Registry::insert(const Info& info)
        {
            if (mIds.find(info.mKey) != mIds.end())
                throw std::domain_error("Trigger key \"" + info.mKey + "\" is already in use");
            if (info.mKey.empty())
                throw std::domain_error("Trigger key can't be an empty string");
            if (info.mL10n.empty())
                throw std::domain_error("Localization context can't be empty");
            Id id = mIds.size();
            mIds[info.mKey] = id;
            mInfo.push_back(info);
            mHandlers.push_back({});
        }

        std::optional<Info> Registry::operator[](std::string_view key)
        {
            auto iter = mIds.find(key);
            if (iter == mIds.end())
                return std::nullopt;
            return mInfo[iter->second];
        }

        void Registry::registerHandler(std::string_view key, const LuaUtil::Callback& callback)
        {
            Id id = safeIdByKey(key);
            mHandlers[id].push_back(callback);
        }

        void Registry::activate(std::string_view key)
        {
            Id id = safeIdByKey(key);
            std::vector<LuaUtil::Callback>& handlers = mHandlers[id];
            handlers.erase(std::remove_if(handlers.begin(), handlers.end(),
                               [&](const LuaUtil::Callback& handler) {
                                   if (!handler.isValid())
                                       return true;
                                   lua_State* lua = handler.state();
                                   LuaUtil::Binding::StackGuard stack(lua);
                                   try
                                   {
                                       handler.invoke(lua, 0);
                                   }
                                   catch (const std::exception& e)
                                   {
                                       Log(Debug::Error) << "Error in callback: " << e.what();
                                   }
                                   return false;
                               }),
                handlers.end());
        }

        void Registry::clear(bool force)
        {
            std::vector<Info> infoToKeep;
            if (!force)
            {
                for (const Info& info : mInfo)
                    if (info.mPersistent)
                        infoToKeep.push_back(info);
            }
            mInfo.clear();
            mHandlers.clear();
            mIds.clear();
            if (!force)
            {
                for (const Info& i : infoToKeep)
                    insert(i);
            }
        }
    }
}
