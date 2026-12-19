#include "vfspackage.hpp"

#include "binding.hpp"
#include "readonly.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <sstream>

#include <components/debug/debuglog.hpp>
#include <components/files/istreamptr.hpp>
#include <components/settings/values.hpp>
#include <components/vfs/manager.hpp>
#include <components/vfs/recursivedirectoryiterator.hpp>

namespace LuaUtil
{
    namespace
    {
        constexpr char fileType[] = "Numidium.Vfs.FileHandle";
        constexpr char cursorType[] = "Numidium.Vfs.DirectoryIterator";
        constexpr int maxReadArguments = 20;
        constexpr std::size_t largeReadThreshold = 1024 * 1024;

        struct FileHandle
        {
            Files::IStreamPtr mFile;
            std::string mName;
        };

        struct DirectoryCursor
        {
            VFS::RecursiveDirectoryIterator mCurrent;
            VFS::RecursiveDirectoryIterator mEnd;
        };

        const VFS::Manager& manager(lua_State* lua)
        {
            return *static_cast<const VFS::Manager*>(lua_touserdata(lua, lua_upvalueindex(1)));
        }

        FileHandle& handle(lua_State* lua, int index = 1)
        {
            return *static_cast<FileHandle*>(luaL_checkudata(lua, index, fileType));
        }

        bool isHandle(lua_State* lua)
        {
            if (lua_type(lua, 1) != LUA_TUSERDATA || !lua_getmetatable(lua, 1))
                return false;
            luaL_getmetatable(lua, fileType);
            const bool result = lua_rawequal(lua, -2, -1);
            lua_pop(lua, 2);
            return result;
        }

        void validateFile(const FileHandle& file)
        {
            if (!file.mFile)
                throw std::runtime_error("Error when handling '" + file.mName + "': attempt to use a closed file.");
        }

        void pushReadResult(lua_State* lua, const FileHandle& file, std::string_view result)
        {
            if (file.mFile && result.size() >= largeReadThreshold && Settings::lua().mLuaDebug)
                Log(Debug::Verbose) << "Read a large data chunk (" << result.size() << " bytes) from '" << file.mName
                                    << "'.";
            Binding::pushString(lua, result);
        }

        int pushError(lua_State* lua, std::string_view message)
        {
            lua_pushnil(lua);
            Binding::pushString(lua, message);
            return 2;
        }

        template <class T>
        bool fitsInteger(lua_Number number)
        {
            const auto limit = std::ldexp(lua_Number{ 1 }, std::numeric_limits<T>::digits);
            return std::trunc(number) == number && number >= -limit && number < limit;
        }

        std::ios_base::seekdir seekDirection(const FileHandle& file, std::string_view whence)
        {
            if (whence == "cur")
                return std::ios_base::cur;
            if (whence == "set")
                return std::ios_base::beg;
            if (whence == "end")
                return std::ios_base::end;
            throw std::runtime_error(
                "Error when handling '" + file.mName + "': invalid seek direction: '" + std::string(whence) + "'.");
        }

        int seek(lua_State* lua)
        {
            FileHandle& file = handle(lua);
            validateFile(file);
            const bool hasDirection = lua_type(lua, 2) == LUA_TSTRING;
            const auto direction
                = hasDirection ? seekDirection(file, Binding::checkString(lua, 2)) : std::ios_base::cur;
            const int offsetIndex = hasDirection ? 3 : 2;
            const auto offset = lua_isnoneornil(lua, offsetIndex) ? 0 : Binding::checkNumber(lua, offsetIndex);
            if (!fitsInteger<long>(offset))
                throw std::runtime_error("Expected an integer file offset");

            std::streamoff position = -1;
            try
            {
                file.mFile->seekg(static_cast<std::streamoff>(offset), direction);
                if (*file.mFile)
                    position = file.mFile->tellg();
            }
            catch (const std::exception& e)
            {
                return pushError(lua, "Failed to seek in file '" + file.mName + "': " + e.what());
            }
            if (position < 0)
                return pushError(lua, "Failed to seek in file '" + file.mName + "'");
            lua_pushnumber(lua, static_cast<lua_Number>(position));
            return 1;
        }

        bool readLine(lua_State* lua, FileHandle& file)
        {
            std::string line;
            if (std::getline(*file.mFile, line))
            {
                pushReadResult(lua, file, line);
                return true;
            }
            lua_pushnil(lua);
            return false;
        }

        bool readCharacters(lua_State* lua, FileHandle& file, std::size_t count)
        {
            auto& stream = *file.mFile;
            if (count == 0 && stream.peek() != EOF)
            {
                lua_pushliteral(lua, "");
                return true;
            }
            const auto start = stream.tellg();
            stream.seekg(0, std::ios_base::end);
            const auto end = stream.tellg();
            stream.seekg(start);
            if (start >= 0 && end > start && stream)
            {
                std::string result(std::min(count, static_cast<std::size_t>(end - start)), '\0');
                if (stream.read(result.data(), static_cast<std::streamsize>(result.size())))
                {
                    pushReadResult(lua, file, result);
                    return true;
                }
            }
            lua_pushnil(lua);
            return false;
        }

        bool readFormatted(lua_State* lua, FileHandle& file, std::string_view format, int argument)
        {
            if (format == "*l" || format == "*line")
                return readLine(lua, file);
            if (format == "*n" || format == "*number")
            {
                double number;
                if (*file.mFile >> number)
                {
                    lua_pushnumber(lua, number);
                    return true;
                }
                lua_pushnil(lua);
                return false;
            }
            if (format == "*a" || format == "*all")
            {
                std::ostringstream out;
                if (file.mFile->peek() != EOF)
                    out << file.mFile->rdbuf();
                pushReadResult(lua, file, out.str());
                return true;
            }
            throw std::runtime_error("Error when handling '" + file.mName + "': bad argument #"
                + std::to_string(argument) + " to 'read' (invalid format)");
        }

        int read(lua_State* lua)
        {
            FileHandle& file = handle(lua);
            validateFile(file);
            const int top = lua_gettop(lua);
            if (top == 1)
            {
                readLine(lua, file);
                return 1;
            }
            if (top - 1 > maxReadArguments || !lua_checkstack(lua, top))
                throw std::runtime_error("Error when handling '" + file.mName + "': too many arguments for 'read'.");

            for (int i = 2; i <= top; ++i)
            {
                bool success = true;
                if (lua_type(lua, i) == LUA_TSTRING)
                    success = readFormatted(lua, file, Binding::checkString(lua, i), i - 1);
                else if (lua_type(lua, i) == LUA_TNUMBER && fitsInteger<int>(lua_tonumber(lua, i)))
                    success
                        = readCharacters(lua, file, static_cast<std::size_t>(static_cast<int>(lua_tonumber(lua, i))));
                if (success)
                    continue;
                if (!file.mFile->eof() && file.mFile->fail())
                    Binding::pushString(lua,
                        "Error when handling '" + file.mName + "': can not read data for argument #"
                            + std::to_string(i - 1));
                break;
            }
            return lua_gettop(lua) - top;
        }

        FileHandle openFile(lua_State* lua)
        {
            const VFS::Path::Normalized path(Binding::checkString(lua, 1));
            return { manager(lua).get(path), std::string(path.value()) };
        }

        int open(lua_State* lua)
        {
            // Invalid or missing arguments are errors. File lookup failures return nil and a message.
            Binding::checkString(lua, 1);
            FileHandle file;
            try
            {
                file = openFile(lua);
            }
            catch (const std::exception& e)
            {
                return pushError(lua, "Can not open file: " + std::string(e.what()));
            }
            Binding::pushUserdata(lua, fileType, std::move(file));
            return 1;
        }

        template <bool AutoClose>
        int nextLine(lua_State* lua)
        {
            FileHandle& file = handle(lua, lua_upvalueindex(1));
            validateFile(file);
            if (!readLine(lua, file) && AutoClose)
                file.mFile.reset();
            return 1;
        }

        int pathsWithPrefix(lua_State* lua)
        {
            const auto range = manager(lua).getRecursiveDirectoryIterator(Binding::checkString(lua, 1));
            Binding::pushUserdata(lua, cursorType, DirectoryCursor{ range.begin(), range.end() });
            Binding::pushFunction<+[](lua_State* state) -> int {
                auto& cursor = *static_cast<DirectoryCursor*>(lua_touserdata(state, lua_upvalueindex(1)));
                if (cursor.mCurrent == cursor.mEnd)
                    lua_pushnil(state);
                else
                {
                    Binding::pushString(state, (*cursor.mCurrent).value());
                    ++cursor.mCurrent;
                }
                return 1;
            }>(lua, 1);
            return 1;
        }

        void registerFileHandle(lua_State* lua)
        {
            if (luaL_newmetatable(lua, fileType))
            {
                Binding::setFunction<+[](lua_State* state) -> int {
                    const auto& file = handle(state);
                    Binding::pushString(
                        state, "FileHandle{'" + file.mName + "'" + (!file.mFile ? ", closed" : "") + "}");
                    return 1;
                }>(lua, "__tostring");
                lua_newtable(lua);
                Binding::setFunction<seek>(lua, "seek");
                Binding::setFunction<read>(lua, "read");
                Binding::setFunction<+[](lua_State* state) -> int {
                    handle(state).mFile.reset();
                    lua_pushboolean(state, true);
                    return 1;
                }>(lua, "close");
                Binding::setFunction<+[](lua_State* state) -> int {
                    handle(state);
                    lua_pushvalue(state, 1);
                    Binding::pushFunction<nextLine<false>>(state, 1);
                    return 1;
                }>(lua, "lines");
                Binding::setFunction<+[](lua_State* state) -> int {
                    const auto& file = handle(state);
                    if (lua_type(state, 2) == LUA_TSTRING && Binding::checkString(state, 2) == "fileName")
                        Binding::pushString(state, file.mName);
                    else
                    {
                        lua_pushvalue(state, 2);
                        lua_rawget(state, lua_upvalueindex(1));
                    }
                    return 1;
                }>(lua, "__index", 1);
            }
            lua_pop(lua, 1);
        }
    }

    void pushVfsPackage(lua_State* lua, const VFS::Manager& vfs)
    {
        registerFileHandle(lua);
        luaL_newmetatable(lua, cursorType);
        lua_pop(lua, 1);

        lua_createtable(lua, 0, 5);
        const auto withVfs = [&]<int (*Function)(lua_State*)>(const char* name) {
            lua_pushlightuserdata(lua, const_cast<VFS::Manager*>(&vfs));
            Binding::setFunction<Function>(lua, name, 1);
        };
        withVfs.operator()<open>("open");
        withVfs.operator()<pathsWithPrefix>("pathsWithPrefix");
        withVfs.operator()<+[](lua_State* state) -> int {
            lua_pushboolean(state, manager(state).exists(VFS::Path::Normalized(Binding::checkString(state, 1))));
            return 1;
        }>("fileExists");
        withVfs.operator()<+[](lua_State* state) -> int {
            Binding::pushUserdata(state, fileType, openFile(state));
            Binding::pushFunction<nextLine<true>>(state, 1);
            return 1;
        }>("lines");
        Binding::setFunction<+[](lua_State* state) -> int {
            if (isHandle(state))
                Binding::pushString(state, handle(state).mFile ? "file" : "closed file");
            else
                lua_pushnil(state);
            return 1;
        }>(lua, "type");
        wrapReadOnly(lua);
    }
}
