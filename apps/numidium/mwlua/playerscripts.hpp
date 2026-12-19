#ifndef MWLUA_PLAYERSCRIPTS_H
#define MWLUA_PLAYERSCRIPTS_H

#include <SDL3/SDL_events.h>

#include <components/sdlutil/events.hpp>

#include "../mwbase/luamanager.hpp"

#include "inputprocessor.hpp"
#include "localscripts.hpp"

namespace MWLua
{

    class PlayerScripts : public LocalScripts
    {
    public:
        PlayerScripts(LuaUtil::LuaState* lua, const LObject& obj)
            : LocalScripts(lua, obj)
            , mInputProcessor(this)
        {
            registerEngineHandlers({ &mConsoleCommandHandlers, &mOnFrameHandlers, &mQuestUpdate,
                &mViewportResizedHandlers, &mUiModeChanged });
        }

        void processInputEvent(const MWBase::LuaManager::InputEvent& event)
        {
            mInputProcessor.processInputEvent(event);
        }

        void onFrame(float dt) { callEngineHandlers(mOnFrameHandlers, dt); }
        void onQuestUpdate(std::string_view questId, int stage) { callEngineHandlers(mQuestUpdate, questId, stage); }

        bool consoleCommand(const std::string& consoleMode, const std::string& command, ObjectId selected)
        {
            callEngineHandlersWith(mConsoleCommandHandlers, [&](lua_State* lua) {
                LuaUtil::Binding::pushString(lua, consoleMode);
                LuaUtil::Binding::pushString(lua, command);
                if (selected.isZeroOrUnset())
                    lua_pushnil(lua);
                else
                    pushCachedObject(lua, LObject(selected));
                return 3;
            });
            return !mConsoleCommandHandlers.mList.empty();
        }

        void onViewportResized(int width, int height) { callEngineHandlers(mViewportResizedHandlers, width, height); }

        // `arg` is either forwarded from MWGui::pushGuiMode or empty
        void uiModeChanged(ObjectId arg)
        {
            if (arg.isZeroOrUnset())
                callEngineHandlers(mUiModeChanged);
            else
                callEngineHandlers(mUiModeChanged, LObject(arg));
        }

    private:
        friend class MWLua::InputProcessor<PlayerScripts>;
        InputProcessor<PlayerScripts> mInputProcessor;
        EngineHandlerList mConsoleCommandHandlers{ "onConsoleCommand" };
        EngineHandlerList mOnFrameHandlers{ "onFrame" };
        EngineHandlerList mQuestUpdate{ "onQuestUpdate" };
        EngineHandlerList mViewportResizedHandlers{ "onViewportResized" };
        EngineHandlerList mUiModeChanged{ "_onUiModeChanged" };
    };

}

#endif // MWLUA_PLAYERSCRIPTS_H
