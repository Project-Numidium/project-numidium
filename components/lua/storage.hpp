#ifndef COMPONENTS_LUA_STORAGE_H
#define COMPONENTS_LUA_STORAGE_H

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "binding.hpp"

namespace LuaUtil
{
    struct Callback;

    class LuaStorage
    {
    public:
        enum class Context
        {
            Global,
            Local,
            Player,
            Menu,
            Load
        };

        LuaStorage() = default;
        ~LuaStorage();
        static void pushPackage(lua_State* lua, Context context, LuaStorage* global, LuaStorage* player);

        void clearTemporaryAndRemoveCallbacks();
        void load(lua_State* lua, const std::filesystem::path& path);
        void save(lua_State* lua, const std::filesystem::path& path) const;

        void pushSection(lua_State* lua, std::string_view name, bool readOnly, bool forMenuScripts = false);
        void pushAllSections(lua_State* lua, bool readOnly = false);
        void visitValues(lua_State* lua, std::string_view section, const std::function<void()>& visitor) const;
        float getNumber(lua_State* lua, std::string_view section, std::string_view key, float fallback);
        bool getBoolean(lua_State* lua, std::string_view section, std::string_view key, bool fallback);
        void setSingleValue(lua_State* lua, std::string_view section, std::string_view key, int index);
        void setSectionValues(lua_State* lua, std::string_view section, int index);

        class Listener
        {
        public:
            virtual ~Listener() = default;
            virtual void valueChanged(lua_State*, std::string_view section, std::string_view key, int index) const = 0;
            virtual void sectionReplaced(lua_State*, std::string_view section, int index) const = 0;
        };
        void setListener(const Listener* listener) { mListener = listener; }
        void setActive(bool active) { mActive = active; }

    private:
        class Value
        {
        public:
            Value() = default;
            Value(lua_State* lua, int index);
            void pushCopy(lua_State* lua) const;
            void pushReadOnly(lua_State* lua) const;

        private:
            std::string mSerializedValue;
            mutable Binding::RegistryRef mReadOnlyValue;
        };

        struct Section
        {
            enum LifeTime
            {
                Persistent,
                GameSession,
                Temporary
            };
            Section(LuaStorage* storage, std::string name);
            ~Section();

            const Value& get(std::string_view key) const;
            void set(lua_State* lua, std::string_view key, int index);
            void setAll(lua_State* lua, int index);
            void pushTable(lua_State* lua) const;
            void runCallbacks(std::optional<std::string_view> changedKey);
            void checkCallbackRecursion() const;

            LuaStorage* mStorage;
            std::string mSectionName;
            std::map<std::string, Value, std::less<>> mValues;
            std::vector<Callback> mCallbacks;
            std::vector<Callback> mMenuScriptsCallbacks;
            LifeTime mLifeTime = Persistent;
        };

        struct SectionView
        {
            std::shared_ptr<Section> mSection;
            bool mReadOnly;
            bool mForMenuScripts;
            static SectionView& get(lua_State* lua);
            Section& writable() const;
        };

        static void registerSection(lua_State* lua);
        template <bool ReadOnly, bool Menu = false>
        static int section(lua_State* lua);
        static int allSections(lua_State* lua);
        const std::shared_ptr<Section>& getSection(std::string_view name);
        void checkIfActive() const;

        std::map<std::string_view, std::shared_ptr<Section>> mData;
        const Listener* mListener = nullptr;
        std::set<const Section*> mRunningCallbacks;
        bool mActive = false;
    };
}

#endif
