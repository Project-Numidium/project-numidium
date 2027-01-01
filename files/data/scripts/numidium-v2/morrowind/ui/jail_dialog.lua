local Services = Numidium.Services
local LocalizeInterface = Services.L10NService.GetContext('Interface')
local MessagePrompt = require('scripts.numidium-v2.morrowind.ui.message_prompt')
local TimeProgress = require('scripts.numidium-v2.morrowind.ui.components.time_progress')

local JailDialog = {}

local function ReleaseMessage(days, changes)
    local strings = Services.L10NService
    local header = if days == 1 then strings:GetGameString('sNotifyMessage42',
        'You have been released after %d day.\nA skill has been affected by your time in prison.')
        else strings:GetGameString('sNotifyMessage43',
            'You have been released after %d days.\nYour skills have been affected by your time in prison.')
    local increased = strings:GetGameString('sNotifyMessage39', 'Your %s skill increased to %d.')
    local decreased = strings:GetGameString('sNotifyMessage44', 'Your %s skill decreased to %d.')
    local names = {}
    local lines = {string.format(header, days)}

    for _, skill in Numidium.MorrowindServices.CharacterService:GetSkills() do
        names[skill.Id] = skill.Name
    end

    for id, before, after in changes:gmatch('([^,:]+):(%d+):(%d+)') do
        local level = tonumber(after)
        local delta = level - tonumber(before)
        local line = string.format(if delta > 0 then increased else decreased, names[id] or id, level)

        if days > 1 then
            line ..= string.format(' (%+d)', delta)
        end

        table.insert(lines, line)
    end

    if #lines == 1 then
        return lines[1]:match('^[^\r\n]+')
    end

    return table.concat(lines, '\n')
end

local function ShowRelease(days, changes)
    local prompt

    local function Dismiss()
        prompt:Destroy()
    end

    prompt = MessagePrompt.ShowChoices(ReleaseMessage(days, changes), {LocalizeInterface('OK')}, Dismiss)
    prompt.Modal.Root.Name = 'JailRelease'
end

local function OnJailServed(days, changes)
    -- The server has settled the sentence. Only presentation runs on the client.
    TimeProgress.new(days, {
        Name = 'JailProgress',
        Fade = 0.5,
        Steps = 100,
        OnFinished = function() ShowRelease(days, changes) end,
    })
end

function JailDialog.Mount()
    local channel = Services.ReplicationService:GetEvent('Numidium.JailServed')
    channel.OnClientEvent:Connect(OnJailServed)
end

return table.freeze(JailDialog)
