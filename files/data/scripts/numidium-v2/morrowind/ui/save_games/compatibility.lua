local Services = Numidium.Services
local Localize = Services.L10NService.GetContext('LuaV2Title')
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local MessagePrompt = require('scripts.numidium-v2.morrowind.ui.message_prompt')

local Compatibility = {}
local prompt

function Compatibility.IsOpen()
    return prompt ~= nil
end

function Compatibility.Cancel()
    if not prompt then
        return false
    end

    prompt:Destroy()
    prompt = nil

    return true
end

function Compatibility.Confirm(files, load)
    if prompt then
        return
    end

    local missing = {}

    for _, name in files or {} do
        if not Services.ContentService.HasFile(name) then
            table.insert(missing, name)
        end
    end

    if #missing == 0 then
        load()
        return
    end

    local text = Localize('MissingSaveFiles') .. '\n\n' .. table.concat(missing, '\n')
    local choices = {LocalizeInterface('No'), LocalizeInterface('Yes')}
    prompt = MessagePrompt.ShowChoices(text, choices, function(index)
        if Compatibility.Cancel() and index == 2 then
            load()
        end
    end)
end

return table.freeze(Compatibility)
