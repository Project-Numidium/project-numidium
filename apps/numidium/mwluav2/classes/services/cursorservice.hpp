#ifndef NUMIDIUM_MWLUAV2_CLASSES_SERVICES_CURSORSERVICE_HPP
#define NUMIDIUM_MWLUAV2_CLASSES_SERVICES_CURSORSERVICE_HPP

#include <map>
#include <memory>
#include <string>
#include <string_view>

struct lua_State;

namespace VFS
{
    class Manager;
}

namespace LuaV2
{
    struct Cursor;
    using CursorHandle = std::shared_ptr<const Cursor>;

    class CursorService
    {
    public:
        explicit CursorService(const VFS::Manager* vfs);

        static void registerTypes(lua_State* lua);
        void registerService(lua_State* lua);
        void update(const CursorHandle& cursor);
        void clear();

    private:
        static int indexService(lua_State* lua);
        static int assignService(lua_State* lua);
        static int registerCursor(lua_State* lua);
        CursorHandle readCustomCursor(lua_State* lua);
        std::string_view ensureCreated(const CursorHandle& cursor);

        const VFS::Manager* mVfs;
        CursorHandle mDefaultCursor;
        std::map<std::string, std::weak_ptr<const Cursor>, std::less<>> mCreated;
        unsigned int mNextId = 0;
    };

    void pushCursor(lua_State* lua, const CursorHandle& cursor);
    CursorHandle readCursor(lua_State* lua, int index);
}

#endif
