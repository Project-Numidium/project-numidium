local UI = Numidium.UI
local LayoutVector = UI.LayoutVector
local MorrowindUI = UI.Morrowind
local Services = Numidium.Services
local L10NService = Services.L10NService
local LocalizeInterface = L10NService.GetContext('Interface')
local Layout = require('scripts.numidium-v2.ui.layout')
local Picker = require('scripts.numidium-v2.morrowind.ui.class.picker')
local RecordPicker = require('scripts.numidium-v2.morrowind.ui.record_picker')
local SpellEffect = require('scripts.numidium-v2.morrowind.ui.spell_effect')

local categories = {
    {Type = 'Ability', Key = 'sBirthsignmenu1', Caption = 'Abilities:'},
    {Type = 'Power', Key = 'sPowers', Caption = 'Powers:'},
    {Type = 'Spell', Key = 'sBirthsignmenu2', Caption = 'Spells:'},
}

local BirthSignDialog = {}
BirthSignDialog.__index = BirthSignDialog

function BirthSignDialog.new(submit)
    local self = setmetatable({}, BirthSignDialog)
    self.Submit = submit
    self.Signs = Numidium.MorrowindServices.CharacterService:GetBirthSigns()
    self.Window = Picker.new('BirthSignDialog', 527, 378)
    self.List = RecordPicker.new(self.Window.Body, self.Signs, 232, 'BirthSignImage')

    local details = Layout.Cell(self.Window.Body, UI.Insets.new(0, 15, 0, 6))
    details.Size = LayoutVector.new(1, 0, 0, 0)
    details.FlexGrow = 1

    self.Scroll = MorrowindUI.ScrollPanel.new()
    self.Scroll.Content.FitHeightToContent = true
    self.Scroll.Root.Parent = details

    self:CreateFooter()
    self:ConnectInputs()

    local current = Services.PlayerService.LocalPlayer.Actor:GetAttribute('BirthSign')
    self.List:Open(self.Window.Modal, current, self.BackButton.Root)

    return self
end

function BirthSignDialog:CreateFooter()
    local footer = self.Window:CreateFooter()
    local back = L10NService:GetGameString('sBack', 'Back')

    self.BackButton = Picker.CreateButton(footer, back, 58, function() self:Finish(2) end)
    self.OkButton = Picker.CreateButton(footer, LocalizeInterface('OK'), 48, function() self:Finish(1) end)
    self.OkButton.SetEnabled(#self.Signs > 0)
end

function BirthSignDialog:ConnectInputs()
    self.List.SelectionChanged:Connect(function(sign) self:ShowSign(sign) end)
    self.List.Accepted:Connect(function() self:Finish(1) end)

    Services.UserInputService.KeyDown:Connect(function(event)
        if event.ScanCodeName == 'Escape' then
            self:Finish(2)
        end
    end, self.Window.Modal.Root)

    Services.UserInputService.GamepadButtonDown:Connect(function(event)
        if event.ButtonName == 'b' then
            self:Finish(2)
        elseif event.ButtonName == 'x' then
            self:Finish(1)
        end
    end, self.Window.Modal.Root)
end

function BirthSignDialog:ShowSign(sign)
    self.List.Artwork.Source = sign.Texture

    if self.Spells then
        self.Spells:Destroy()
    end

    self.Spells = Layout.Column(self.Scroll.Content)
    self.Spells.Size = LayoutVector.new(1, 0, 0, 0)
    self.Spells.FitHeightToContent = true

    for _, category in ipairs(categories) do
        self:ShowCategory(sign.Spells, category)
    end

    self.Scroll.SetPosition(0, 0)
end

function BirthSignDialog:ShowCategory(spells, category)
    local hasHeading = false

    for _, spell in ipairs(spells) do
        if spell.Type ~= category.Type then
            continue
        end

        if not hasHeading then
            Picker.CreateLabel(self.Spells, L10NService:GetGameString(category.Key, category.Caption))
            hasHeading = true
        end

        local name = Picker.CreateLabel(self.Spells, spell.Name)
        name.TextColor = MorrowindUI.Constants.TextColor

        for _, effect in ipairs(spell.Effects) do
            local row = SpellEffect.new(effect, spell.Type == 'Ability')
            row.Parent = self.Spells
        end
    end
end

function BirthSignDialog:Finish(choice)
    local sign = self.Signs[self.List.Selected]

    if sign then
        self.Submit(choice, {sign.Id})
    elseif choice == 2 then
        self.Submit(choice)
    end
end

function BirthSignDialog:Destroy()
    self.List:Destroy()
    self.Window:Destroy()
end

return table.freeze(BirthSignDialog)
