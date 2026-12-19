local util = require('numidium.util')

local player = nil

local function printToConsole(...)
    local strs = {}
    for i = 1, select('#', ...) do
        strs[i] = tostring(select(i, ...))
    end
    player:sendEvent('NumidiumConsolePrint', table.concat(strs, '\t'))
end

local function printRes(...)
    if select('#', ...) >= 0 then
        printToConsole(...)
    end
end

local env = {
    I = require('numidium.interfaces'),
    util = require('numidium.util'),
    storage = require('numidium.storage'),
    core = require('numidium.core'),
    types = require('numidium.types'),
    vfs = require('numidium.vfs'),
    markup = require('numidium.markup'),
    async = require('numidium.async'),
    world = require('numidium.world'),
    aux_util = require('numidium_aux.util'),
    calendar = require('numidium_aux.calendar'),
    time = require('numidium_aux.time'),
    view = require('numidium_aux.util').deepToString,
    print = printToConsole,
    exit = function() player:sendEvent('NumidiumConsoleExit') end,
    help = function() player:sendEvent('NumidiumConsoleHelp') end,
}
env._G = env
setmetatable(env, {__index = _G, __metatable = false})
_G = nil

local function executeLuaCode(code)
    local fn
    local ok, err = pcall(function() fn = util.loadCode('return ' .. code, env) end)
    if ok then
        ok, err = pcall(function() printRes(fn()) end)
    else
        ok, err = pcall(function() util.loadCode(code, env)() end)
    end
    if not ok then
        player:sendEvent('NumidiumConsoleError', err)
    end
end

return {
    eventHandlers = {
        NumidiumConsoleEval = function(data)
            player = data.player
            env.selected = data.selected
            executeLuaCode(data.code)
            if env.selected ~= data.selected then
                local ok, err = pcall(function() player:sendEvent('NumidiumConsoleSetSelected', env.selected) end)
                if not ok then player:sendEvent('NumidiumConsoleError', err) end
            end
        end,
        NumidiumConsoleStartLocal = function(data)
            player = data.player
            ok, err = pcall(function()
                if not data.selected:hasScript('scripts/numidium/console/local.lua') then
                    data.selected:addScript('scripts/numidium/console/local.lua')
                end
            end)
            if ok then
                player:sendEvent('NumidiumConsoleSetContext', data.selected)
            else
                player:sendEvent('NumidiumConsoleError', err)
            end
        end,
        NumidiumConsoleStopLocal = function(obj)
            if obj:hasScript('scripts/numidium/console/local.lua') then
                obj:removeScript('scripts/numidium/console/local.lua')
            end
        end,
    },
}

