local Services = Numidium.Services
local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local Alignment = Numidium.Enum.Alignment
local Layout = require('scripts.numidium-v2.ui.layout')
local Image = require('scripts.numidium-v2.morrowind.ui.components.image')
local Picker = require('scripts.numidium-v2.morrowind.ui.class.picker')
local Controls = require('scripts.numidium-v2.morrowind.ui.inventory.controls')
local MessageStack = require('scripts.numidium-v2.morrowind.ui.message_stack')
local LevelRules = require('scripts.numidium-v2.morrowind.level_rules')
local Interface = Services.L10NService.GetContext('Interface')
local L10NService = Services.L10NService
local coinTexture = 'icons/tx_goldicon.dds'

local LevelUp = {}
LevelUp.__index = LevelUp

-- Unlike the class interview, later specializations can override earlier matches.
-- A few tie breakers use the raw lifetime counts rather than the fractions.
local function Artwork(combat, magic, stealth)
    local total = combat + magic + stealth

    if total == 0 then
        return 'acrobat'
    end

    local c = math.floor(combat * 10 / total)
    local m = math.floor(magic * 10 / total)
    local s = math.floor(stealth * 10 / total)
    local id = 'acrobat'

    if c >= 7 then
        id = 'warrior'
    elseif c == 6 then
        id = if s == 1 then 'barbarian' elseif s == 3 then 'crusader' else 'knight'
    elseif c == 5 then
        id = if s == 3 then 'scout' else 'archer'
    elseif c == 4 then
        id = 'rogue'
    end

    if m >= 7 then
        id = 'mage'
    elseif m == 6 then
        id = if c == 2 then 'sorcerer' elseif combat == 3 then 'healer' else 'battlemage'
    elseif m == 5 then
        id = 'witchhunter'
    elseif m == 4 then
        id = 'spellsword'
    end

    if s >= 7 then
        id = 'thief'
    elseif s == 6 then
        id = if m == 1 then 'agent' elseif magic == 3 then 'assassin' else 'acrobat'
    elseif s == 5 then
        id = if magic == 3 then 'monk' else 'pilgrim'
    elseif s == 3 and m == 3 then
        id = 'bard'
    end

    return id
end

local function Setting(key)
    local record = Numidium.Morrowind.Records.GameSettings:Get(key)
    return record and record.Value
end

local function Coin(parent)
    return Image.new(parent, coinTexture, LayoutVector.new(0, 16, 0, 16))
end

function LevelUp.new(channel, revision, level, combat, magic, stealth)
    local self = setmetatable({}, LevelUp)
    self.Channel = channel
    self.Revision = revision
    self.Level = level
    self.Artwork = Artwork(combat, magic, stealth)
    self:Refresh()

    local triumph = 'music/special/mw_triumph.mp3'

    if Services.VFSService.FileExists(triumph) then
        Services.SoundService.PlayMusic(triumph)
    end

    return self
end

function LevelUp:Refresh()
    if self.Window then
        self:Destroy()
    end

    self.Pending = false
    self.Selected = {}
    self.Rows = {}
    self.Opposite = {}
    self.Buttons = {}
    self.Coins = {}
    local character = Services.PlayerService.LocalPlayer.Actor.Morrowind
    self.Gains, self.Count = LevelRules.Choices(character, Setting)

    local width = math.min(424, UI.Root.AbsoluteSize.X - 24)
    local body = Layout.Column(nil, 8)
    body.Size = LayoutVector.new(0, width, 0, 0)
    body.FitHeightToContent = true
    body.FlexAlignItems = Alignment.Center

    local artWidth = math.min(391, width)
    local art = Picker.CreateArtwork(body, LayoutVector.new(0, artWidth, 0, math.floor(artWidth * 198 / 391)))
    art.Source = Picker.GetArtworkPath(self.Artwork)

    local heading = L10NService:GetGameString('sLevelUpMenu1', 'You have ascended to Level')
    Controls.CreateLabel(body, heading .. ' ' .. self.Level)
    local description = L10NService:GetFallbackString('Level_Up_Level' .. self.Level)
    local text = UI.Morrowind.Label.new()
    text.Text = if description ~= '' then description else L10NService:GetFallbackString('Level_Up_Default')
    text.TextAlignH = Alignment.Start
    text.TextWrapped = true
    text.FitHeightToContent = true
    text.Size = LayoutVector.new(0, artWidth, 0, 0)
    text.Parent = body

    local coins = Layout.Row(body, 33)
    coins.Size = LayoutVector.new(1, 0, 0, 16)
    coins.FlexJustifyContent = Numidium.Enum.Justification.Center

    for i = 1, self.Count do
        local slot = UI.Frame.new()
        slot.Size = LayoutVector.new(0, 16, 0, 16)
        slot.Parent = coins
        self.Coins[i] = Coin(slot)
    end

    local columns = Layout.Row(body)
    columns.Size = LayoutVector.new(1, 0, 0, 84)
    local attributes = Numidium.MorrowindServices.CharacterService:GetAttributes()
    local column

    for i, entry in attributes do
        if i == 1 or i == 5 then
            column = Layout.Column(columns)
            column.Size = LayoutVector.new(0.5, if i == 1 then -26 else 26, 1, 0)
        end

        self:CreateRow(column, entry, character.Stats.Attributes[entry.Id].Base)

        if i > 4 then
            local left = self.Rows[attributes[i - 4].Id]
            local right = self.Rows[entry.Id]

            if left.Label and right.Label then
                self.Opposite[left.Target] = right.Target
                self.Opposite[right.Target] = left.Target
            end
        end
    end

    local ok = Controls.CreateButton(body, Interface('OK'))
    ok.Root.MinWidth = 48
    ok.Root.FlexAlignSelf = Alignment.End
    ok.Activated:Connect(function() self:Submit() end)
    self:AddFocusTarget(ok.Root)

    local height = body.AbsoluteSize.Y + 24
    self.Window = Picker.new('LevelUp', width + 24, math.min(height, UI.Root.AbsoluteSize.Y))
    self.Window.Modal.Root:FindFirstDescendantByName('Background').Opacity = 1

    if height > UI.Root.AbsoluteSize.Y then
        local scroll = UI.Morrowind.ScrollPanel.new()
        scroll.Root.Parent = self.Window.Body
        scroll.Content.FitHeightToContent = true
        body.Size = LayoutVector.new(1, 0, 0, 0)
        body.Parent = scroll.Content

        for _, button in self.Buttons do
            scroll.RevealOnFocus(button)
        end
    else
        body.Parent = self.Window.Body
    end

    for i, entry in attributes do
        self.Window:BindTooltip(self.Rows[entry.Id].Target, attributes, i)
    end

    self.Window.Modal.Open(self.Buttons[1])
end

function LevelUp:AddFocusTarget(root)
    table.insert(self.Buttons, root)
    local index = #self.Buttons

    local function Navigate(key, shift)
        local offset

        if key == 'Tab' then
            offset = if shift then -1 else 1
        elseif key == 'Up' or key == 'dpup' then
            offset = -1
        elseif key == 'Down' or key == 'dpdown' then
            offset = 1
        elseif key == 'Left' or key == 'Right' or key == 'dpleft' or key == 'dpright' then
            local other = self.Opposite[root]

            if other then
                other:Focus()
            end
        elseif key == 'x' then
            self:Submit()
        end

        if offset then
            self.Buttons[(index - 1 + offset) % #self.Buttons + 1]:Focus()
        end
    end

    root.KeyDown:Connect(function(event) Navigate(event.ScanCodeName, event.Shift) end)
    root.GamepadButtonDown:Connect(function(event) Navigate(event.ButtonName) end)
end

function LevelUp:CreateRow(parent, entry, base)
    local id = entry.Id
    local gain = self.Gains[id]
    local row = Layout.Row(parent)
    row.Size = LayoutVector.new(1, 0, 0, 20)
    row.FlexAlignItems = Alignment.Center

    local prefix = UI.Frame.new()
    prefix.Size = LayoutVector.new(0, 52, 0, 20)
    prefix.Parent = row
    local coin = Coin(prefix)
    coin.Position = LayoutVector.new(0, if gain and gain > 1 then 10 else 30, 0, 2)
    coin.Visible = false

    if gain and gain > 1 then
        local multiplier = UI.Morrowind.Label.new(prefix, 'x' .. gain, LayoutVector.new(0, 20, 0, 20), LayoutVector.new(0, 32, 0, 0))
        multiplier.TextAlignV = Alignment.Center
    end

    local target

    if gain then
        local button = Picker.CreateItem(row, '', false, function() self:Toggle(id) end)
        target = button.Root
        target.Size = LayoutVector.new(0, 0, 0, 20)
        target.FlexGrow = 1
        self:AddFocusTarget(target)
        self.Rows[id] = {Target = target, Label = button.Label, Coin = coin, Base = base, Name = entry.Name}
        button.Label.Text = entry.Name .. ' ' .. math.floor(base)
    else
        target = UI.Morrowind.Label.new(row, entry.Name .. ' 100', LayoutVector.new(0, 130, 0, 20))
        target.TextColor = Numidium.Colors:FromHex('#b3a887')
        self.Rows[id] = {Target = target}
    end
end

function LevelUp:Toggle(id)
    if self.Pending then
        return
    end

    local index = table.find(self.Selected, id)

    if index then
        table.remove(self.Selected, index)
    else
        self.Selected[math.min(self.Count, #self.Selected + 1)] = id
    end

    for i, coin in self.Coins do
        coin.Visible = i > #self.Selected
    end

    for name, gain in self.Gains do
        local row = self.Rows[name]
        local selected = table.find(self.Selected, name) ~= nil
        row.Coin.Visible = selected
        row.Label.Text = row.Name .. ' ' .. math.floor(row.Base + (if selected then gain else 0))
    end
end

function LevelUp:Submit()
    if self.Pending then
        return
    end

    if #self.Selected < self.Count then
        local messages = MessageStack.Get()
        messages.Root:BringToFront()
        messages:Show(L10NService:GetGameString('sNotifyMessage36', 'You have to distribute all your points before exiting.'))
        return
    end

    self.Pending = true
    self.Channel:FireServer('LevelUp', self.Revision, table.unpack(self.Selected))
end

function LevelUp:Destroy()
    self.Window:HideTooltip()
    self.Window:Destroy()
end

return table.freeze(LevelUp)
