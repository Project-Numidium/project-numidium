#include <gtest/gtest.h>

#include <components/lua/luastate.hpp>
#include <components/lua/vfspackage.hpp>
#include <components/testing/util.hpp>

namespace
{
    TEST(LuaVfsPackage, FileHandlesAndIterators)
    {
        TestingNumidium::VFSTestFile content("first\n34.5\nlast");
        TestingNumidium::VFSTestFile script(R"lua(
            local vfs = require('numidium.vfs')
            local path = 'Test\\Lines.txt'
            assert(vfs.fileExists(path))
            assert(not vfs.fileExists('absent'))
            local missing, message = vfs.open('absent')
            assert(missing == nil and type(message) == 'string')
            assert(not pcall(vfs.lines, 'absent'))
            assert(not pcall(function() vfs.open = nil end))

            local f = assert(vfs.open(path))
            assert(f.fileName == 'test/lines.txt' and vfs.type(f) == 'file')
            assert(vfs.type({}) == nil)
            assert(tostring(f) == "FileHandle{'test/lines.txt'}")
            assert(not pcall(function() f.fileName = 'new' end))
            assert(f:seek() == 0 and f:read(0) == '')
            local first, number, newline, last, eof = f:read('*l', '*n', 1, '*l', '*l')
            assert(first == 'first' and number == 34.5 and newline == '\n' and last == 'last' and eof == nil)
            assert(f:read('*a') == '')
            assert(f:close() and vfs.type(f) == 'closed file')
            assert(not pcall(function() f:read() end))

            local other = assert(vfs.open(path))
            assert(other:seek('end', -4) == 11 and other:read(4) == 'last')
            assert(other:seek('set') == 0)
            assert(other:seek(2) == 2 and other:read(3) == 'rst')
            local lines = other:lines()
            assert(other:seek('set') == 0)
            other = nil
            assert(lines() == 'first' and lines() == '34.5' and lines() == 'last' and lines() == nil)
            assert(lines() == nil)
            local automatic = vfs.lines(path)
            assert(automatic() == 'first' and automatic() == '34.5' and automatic() == 'last')
            assert(automatic() == nil and not pcall(automatic))
            local paths = vfs.pathsWithPrefix('Test/')
            assert(paths() == 'test/lines.txt' and paths() == nil)
            return true
        )lua");
        const auto vfs = TestingNumidium::createTestVFS({ { VFS::Path::NormalizedView("test/lines.txt"), &content },
            { VFS::Path::NormalizedView("test.lua"), &script } });
        LuaUtil::LuaState state(vfs.get(), nullptr);
        state.protectedStackCall([&](lua_State* lua) {
            LuaUtil::pushVfsPackage(lua, *vfs);
            state.addCommonPackage("numidium.vfs", lua, -1);
            lua_pop(lua, 1);
        });
        state.protectedStackCall([&](lua_State* lua) {
            state.pushSandboxResult(VFS::Path::Normalized("test.lua"));
            EXPECT_TRUE(lua_toboolean(lua, -1));
        });
        state.protectedStackCall([&](lua_State* lua) {
            state.pushSandboxResult(VFS::Path::Normalized("test.lua"), "VFS test", {}, {});
            EXPECT_TRUE(lua_toboolean(lua, -1));
            lua_pop(lua, 1);
        });
    }
}
