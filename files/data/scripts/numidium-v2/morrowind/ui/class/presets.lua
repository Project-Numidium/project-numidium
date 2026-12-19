local Services = Numidium.Services
local L10NService = Services.L10NService
local LocalizeInterface = L10NService.GetContext('Interface')
local RecordPicker = require('scripts.numidium-v2.morrowind.ui.record_picker')
local Picker = require('scripts.numidium-v2.morrowind.ui.class.picker')
local ClassStats = require('scripts.numidium-v2.morrowind.ui.class.stats')

local Presets = {}
Presets.__index = Presets

function Presets.new(submit, onBack)
    local self = setmetatable({}, Presets)
    self.Submit = submit
    self.Window = Picker.new('ClassList', 491, 316)
    self.Classes = Presets.GetPlayableClasses()
    self.List = RecordPicker.new(self.Window.Body, self.Classes, 194, 'ClassImage')
    self.Stats = ClassStats.new(self.Window)

    self.List.SelectionChanged:Connect(function(record)
        self.List.Artwork.Source = Picker.GetArtworkPath(record.Id)
        self.Stats:ShowClass(record)
    end)
    self.List.Accepted:Connect(function() self:Confirm() end)
    self:CreateFooter(onBack)

    return self
end

function Presets.GetPlayableClasses()
    local Specialization = Numidium.Morrowind.Enum.Specialization
    local specializations = {
        [Specialization.Combat] = 'combat',
        [Specialization.Magic] = 'magic',
        [Specialization.Stealth] = 'stealth',
    }

    local classes = {}

    for _, record in Numidium.Morrowind.Records.Classes:GetAll() do
        local specialization = specializations[record.Specialization]

        if record.IsPlayable and specialization then
            table.insert(classes, {
                Id = string.lower(record.RecordId),
                Name = record.Name,
                Specialization = specialization,
                FavoriteAttributes = record.FavoriteAttributes,
                MajorSkills = record.MajorSkills,
                MinorSkills = record.MinorSkills,
            })
        end
    end

    return classes
end

function Presets:CreateFooter(onBack)
    local footer = self.Window:CreateFooter()
    local back = L10NService:GetGameString('sBack', 'Back')

    self.BackButton = Picker.CreateButton(footer, back, 58, onBack)
    self.OkButton = Picker.CreateButton(footer, LocalizeInterface('OK'), 48, function() self:Confirm() end)
    self.OkButton.SetEnabled(#self.Classes > 0)
end

function Presets:Open()
    local actor = Services.PlayerService.LocalPlayer.Actor
    local current = actor:GetAttribute('Class') or (actor.Morrowind and actor.Morrowind.ClassId)

    self.List:Open(self.Window.Modal, current, self.BackButton.Root)
end

function Presets:Close()
    self.Window:HideTooltip()
    self.Window.Modal.Close()
end

function Presets:Confirm()
    if self.List.Selected then
        self.Submit(1, {self.Classes[self.List.Selected].Id})
    end
end

function Presets:Destroy()
    self.List:Destroy()
    self.Window:Destroy()
end

return table.freeze(Presets)
