local Services = Numidium.Services
local L10NService = Services.L10NService
local Generation = require('scripts.numidium-v2.morrowind.ui.class.generation')
local Interview = require('scripts.numidium-v2.morrowind.ui.class.interview')
local Presets = require('scripts.numidium-v2.morrowind.ui.class.presets')
local Picker = require('scripts.numidium-v2.morrowind.ui.class.picker')
local Form = require('scripts.numidium-v2.morrowind.ui.class.form')

local ClassDialog = {}
ClassDialog.__index = ClassDialog

function ClassDialog.new(submit, speaker)
    local self = setmetatable({}, ClassDialog)
    self.Submit = submit
    self.Speaker = speaker

    self:CreateMenu()
    self:ConnectInputs()
    self:ShowMenu()

    return self
end

function ClassDialog:CreateMenu()
    local questions = L10NService:GetGameString('sClassChoiceMenu1', 'Answer his questions (Generates Class)')
    local presets = L10NService:GetGameString('sClassChoiceMenu2', 'Give him the info (Pick from Class List)')
    local custom = L10NService:GetGameString('sClassChoiceMenu3', 'Fill out forms yourself (Create Custom Class)')
    local back = L10NService:GetGameString('sBack', 'Back')
    local width = 0

    for _, caption in ipairs({questions, presets, custom, back}) do
        width = math.max(width, Services.FontService:MeasureText(caption).X)
    end

    self.Menu = Picker.new('ClassChoice', width + 52, 146)
    self.Menu.Body.FlexGap = 6
    self.Menu.Body.FlexAlignItems = Numidium.Enum.Alignment.Center
    self.Menu.Body.FlexJustifyContent = Numidium.Enum.Justification.Center

    self.Questions = Generation.LoadQuestions()
    self.QuestionsButton = Picker.CreateButton(self.Menu.Body, questions, 0, function() self:ShowInterview() end)
    self.QuestionsButton.SetEnabled(self.Questions ~= nil)

    self.PresetsButton = Picker.CreateButton(self.Menu.Body, presets, 0, function() self:ShowPresets() end)
    self.CustomButton = Picker.CreateButton(self.Menu.Body, custom, 0, function() self:ShowCustom() end)
    Picker.CreateButton(self.Menu.Body, back, 44, function() self:Back() end)
end

function ClassDialog:ShowMenu(focus)
    self.Menu.Modal.Open(focus or self.CustomButton.Root)
end

function ClassDialog:ShowInterview()
    self.Menu.Modal.Close()
    self.Interview = Interview.new(self.Questions, self.Submit, function() self:Back() end, self.Speaker)
end

function ClassDialog:ShowCustom()
    self.Menu.Modal.Close()
    self.Form = self.Form or Form.new(self.Submit, function() self:ShowMenu() end)
    self.Form:Open()
end

function ClassDialog:ShowPresets()
    self.Menu.Modal.Close()

    self.Presets = self.Presets or Presets.new(self.Submit, function() self:Back() end)
    self.Presets:Open()
end

function ClassDialog:Back()
    if self.Interview then
        self.Interview:Destroy()
        self.Interview = nil
        self:ShowMenu(self.QuestionsButton.Root)
    elseif self.Presets and self.Presets.Window.Modal.Root.Visible then
        self.Presets:Close()
        self:ShowMenu(self.PresetsButton.Root)
    elseif self.Menu.Modal.Root.Visible then
        self.Submit(2)
    else
        self.Form:Back()
    end
end

function ClassDialog:ConnectInputs()
    Services.UserInputService.KeyDown:Connect(function(event)
        if event.ScanCodeName == 'Escape' then
            self:Back()
        end
    end, self.Menu.Modal.Root)

    Services.UserInputService.GamepadButtonDown:Connect(function(event)
        if event.ButtonName == 'b' then
            self:Back()
        elseif event.ButtonName == 'x' and self.Presets and self.Presets.Window.Modal.Root.Visible then
            self.Presets:Confirm()
        elseif event.ButtonName == 'x' and self.Form and self.Form.Window.Modal.Root.Visible then
            self.Form:Confirm()
        end
    end, self.Menu.Modal.Root)
end

function ClassDialog:Destroy()
    if self.Interview then
        self.Interview:Destroy()
    end

    if self.Presets then
        self.Presets:Destroy()
    end

    if self.Form then
        self.Form:Destroy()
    end

    self.Menu:Destroy()
end

return table.freeze(ClassDialog)
