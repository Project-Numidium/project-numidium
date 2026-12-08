#include "types.hpp"

#include "nativerecord.hpp"

#include <components/esm4/loadterm.hpp>
#include <components/lua/utilpackage.hpp>
#include <components/misc/convert.hpp>
#include <components/misc/resourcehelpers.hpp>
#include <components/resource/resourcesystem.hpp>

namespace MWLua
{

    void addESM4TerminalBindings(lua_State* lua, const Context&)
    {
        addRecordFunctionBinding<ESM4::Terminal>(lua, "ESM4Terminal");

        Types::RecordFields<ESM4::Terminal, false> record(lua, "ESM4_Terminal");
        record.idProperty(true);
        record.field<&ESM4::Terminal::mEditorId>("editorId");
        record.field<&ESM4::Terminal::mText>("text");
        record.field<&ESM4::Terminal::mResultText>("resultText");
        record.field<&ESM4::Terminal::mFullName>("name");
        record.model();
        record.finish();
    }
}
