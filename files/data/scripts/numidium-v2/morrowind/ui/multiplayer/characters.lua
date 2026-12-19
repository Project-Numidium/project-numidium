local NetworkService = Numidium.Services.NetworkService
local Localize = Numidium.Services.L10NService.GetContext('LuaV2Title')
local Controls = require('scripts.numidium-v2.morrowind.ui.multiplayer.controls')

local Characters = {}
Characters.__index = Characters

function Characters.new(menu)
    local self = setmetatable({}, Characters)
    self.Menu = menu
    self.Rows = {}

    local root, body = Controls.CreateWindow('MPChoose', 490, 342)
    self.Root = root
    self.Root.Parent = menu.Root

    Controls.CreateLabel(body, NetworkService:GetWorldName())

    self.Portable = {}
    local roster, canCreate = NetworkService:GetCharacters()
    local column, scroll = Controls.CreateList(body, math.max(1, #roster))

    for index, character in roster do
        local suffix = if character.IsDefault then Localize('MPLast') else nil
        if character.IsPortable then
            suffix = Localize('MPLocalCharacter')
            self.Portable[character.Id] = true
        end

        local item = Controls.CreateItem(column, scroll, 'Character' .. index, character.Name, suffix)
        self.Rows[character.Id] = item

        item.Activated:Connect(function(event) self:Choose(character.Id, event) end)
    end

    self.Warning = Controls.CreateLabel(body, '')
    local footer = Controls.CreateRow(body)

    self.New = Controls.CreateButton(footer, 'MPNewCharacter', function() self:Create() end)
    self.New.SetEnabled(canCreate)
    Controls.Spacer(footer)

    local leave = if NetworkService:IsHosting() then 'MPStopHost' else 'MPDisconnect'
    Controls.CreateButton(footer, leave, function() self:Back() end)
    self.Play = Controls.CreateButton(footer, 'MPPlay', function() self:PlaySelected() end)
    self.Play.SetEnabled(#roster > 0)

    if #roster == 0 then
        Controls.CreateLabel(column, Localize('MPEmpty'))
        self:Create()
    else
        self:Choose(roster[1].Id)
        self.Rows[self.Selected].Root:Focus()
    end

    if not canCreate then
        self.Warning.Text = Localize('MPFullRoster')
    end

    return self
end

function Characters:Choose(id, event)
    self.Selected = id

    for key, item in self.Rows do
        item.SetSelected(id == key)
    end

    if event and ((event.Clicks or 0) >= 2 or event.ScanCodeName == 'Return'
        or event.ScanCodeName == 'Keypad Enter' or event.ButtonName == 'a') then
        self:PlaySelected()
    end
end

function Characters:PlaySelected()
    local id = self.Selected

    if self.Portable[id] and not NetworkService:IsHosting() then
        self.Menu.Dialogs:Confirm('MPLocalCharacter', Localize('MPSharedHint'), 'MPPlay',
            function() self.Menu.Controller:Play(id) end)
    elseif id then
        self.Menu.Controller:Play(id)
    end
end

function Characters:Create(initial)
    self.Menu.Dialogs:Name('MPNewCharacter', 'MPCharacterHint', 'MPName', 'MPCreatePlay',
        function(name) self.Menu.Controller:Create(name) end, initial)
end

function Characters:Reject(name)
    if name then
        self:Create(name)
        self.Menu.Dialogs.Error.Text = Localize('MPNameRejected')
    else
        self.Warning.Text = Localize('MPRejected')
    end
end

function Characters:UpdateTimeout(seconds)
    if seconds > 30 or self.LastWarning == seconds then
        return
    end

    self.LastWarning = seconds
    local label = self.Menu.Dialogs.Error or self.Warning
    label.Text = Localize('MPTimeLeft') .. ' ' .. tostring(seconds)
end

function Characters:Back()
    if NetworkService:IsHosting() then
        self.Menu.Dialogs:Confirm('MPStopHost', Localize('MPStopHint'), 'MPStopHost',
            function() self.Menu.Controller:Cancel() end)
    else
        self.Menu.Controller:Cancel()
    end
end

return table.freeze(Characters)
